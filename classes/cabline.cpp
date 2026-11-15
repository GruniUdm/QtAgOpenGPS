#include "cabline.h"
#include "vec2.h"
#include "glm.h"
#include "cvehicle.h"
#include "cboundary.h"
#include "cyouturn.h"
#include "ctram.h"
#include "cahrs.h"
#include "ctrack.h"
#include "backend.h"
#include <QOpenGLFunctions>
#include <QColor>
#include "glutils.h"
#include "cnmea.h"
#include "settingsmanager.h"
#include "modulecomm.h"
#include "mainwindowstate.h"

//??? why does CABLine refer to mf.ABLine? Isn't there only one instance and
//thus was can just use "this."  If this is wrong, we'll remove this and fix it.

CABLine::CABLine(QObject *parent) : QObject(parent)
{
    //abLength = property_setAB_lineLength; ?
    abLength = 2000;
}

void CABLine::BuildCurrentABLineList(Vec3 pivot,
                                     double secondsSinceStart,
                                     CTrk &track,
                                     const CYouTurn &yt,
                                     const CVehicle &vehicle)
{
    double tool_width = SettingsManager::instance()->vehicle_toolWidth();
    double tool_overlap = SettingsManager::instance()->vehicle_toolOverlap();
    double tool_offset = SettingsManager::instance()->vehicle_toolOffset();

    double dx, dy;

    abHeading = track.heading;

    // ✅ CONDITION 1: C# CABLine.cs line 92
    if (!isABValid || ((secondsSinceStart - lastSecond) > 0.66 && (!MainWindowState::instance()->isBtnAutoSteerOn() || ModuleComm::instance()->steerSwitchHigh())))
    {
        lastSecond = secondsSinceStart;

        double dx, dy;

        // Extend AB line points
        track.endPtA.easting = track.ptA.easting - (sin(abHeading) * abLength);
        track.endPtA.northing = track.ptA.northing - (cos(abHeading) * abLength);

        track.endPtB.easting = track.ptB.easting + (sin(abHeading) * abLength);
        track.endPtB.northing = track.ptB.northing + (cos(abHeading) * abLength);

        //move the ABLine over based on the overlap amount set in
        widthMinusOverlap = tool_width - tool_overlap;

        //x2-x1
        dx = track.endPtB.easting - track.endPtA.easting;
        //z2-z1
        dy = track.endPtB.northing - track.endPtA.northing;

        distanceFromRefLine = ((dy * CVehicle::instance()->guidanceLookPos.easting) - (dx * CVehicle::instance()->guidanceLookPos.northing) + (track.endPtB.easting
                                * track.endPtA.northing) - (track.endPtB.northing * track.endPtA.easting))
                                    / sqrt((dy * dy) + (dx * dx));

        distanceFromRefLine -= (0.5 * widthMinusOverlap);

        isHeadingSameWay = M_PI - fabs(fabs(pivot.heading - abHeading) - M_PI) < glm::PIBy2;

        //if (yt.isYouTurnTriggered && !yt.isGoingStraightThrough) isHeadingSameWay = !isHeadingSameWay;

        //Which ABLine is the vehicle on, negative is left and positive is right side
        double RefDist = (distanceFromRefLine + (isHeadingSameWay ? tool_offset : -tool_offset) - track.nudgeDistance) / widthMinusOverlap;

        if (RefDist < 0) howManyPathsAway = (int)(RefDist - 0.5);
        else howManyPathsAway = (int)(RefDist + 0.5);
    }

    // ✅ CONDITION 2: C# CABLine.cs line 132
    if (!isABValid || howManyPathsAway != lastHowManyPathsAway || (isHeadingSameWay != lastIsHeadingSameWay && tool_offset != 0))
    {
        isABValid = true;
        lastHowManyPathsAway = howManyPathsAway;
        lastIsHeadingSameWay = isHeadingSameWay;

        widthMinusOverlap = tool_width - tool_overlap;

        double distAway = widthMinusOverlap * howManyPathsAway + (isHeadingSameWay ? -tool_offset : tool_offset) + track.nudgeDistance;

        distAway += (0.5 * widthMinusOverlap);

        //move the curline as well.
        Vec2 nudgePtA(track.ptA.easting, track.ptA.northing);
        Vec2 nudgePtB(track.ptB.easting, track.ptB.northing);

        //depending which way you are going, the offset can be either side
        Vec2 point1((cos(-abHeading) * distAway) + nudgePtA.easting,
                    (sin(-abHeading) * distAway) + nudgePtA.northing);

        Vec2 point2((cos(-abHeading) * distAway) + nudgePtB.easting,
                    (sin(-abHeading) * distAway) + nudgePtB.northing);

        //create the new line extent points for current ABLine based on original heading of AB line
        currentLinePtA.easting = point1.easting - (sin(abHeading) * abLength);
        currentLinePtA.northing = point1.northing - (cos(abHeading) * abLength);

        currentLinePtB.easting = point2.easting + (sin(abHeading) * abLength);
        currentLinePtB.northing = point2.northing + (cos(abHeading) * abLength);

        currentLinePtA.heading = abHeading;
        currentLinePtB.heading = abHeading;
    }

    // Phase 6.0.43 BUG FIX: DO NOT modify howManyPathsAway here!
    // The +1 adjustment for display is now handled in TrackNum.qml (UI layer)
    // Modifying it here breaks CONDITION 2 comparison in subsequent frames
}

void CABLine::GetCurrentABLine(Vec3 pivot, Vec3 steer,
                               bool isBtnAutoSteerOn,
                               CVehicle &vehicle,
                               CYouTurn &yt,
                               const CAHRS &ahrs,
                               CNMEA &pn
                               )
{
    double dx, dy;
    double purePursuitIntegralGain = SettingsManager::instance()->vehicle_purePursuitIntegralGainAB();
    double wheelBase = SettingsManager::instance()->vehicle_wheelbase();
    double maxSteerAngle = SettingsManager::instance()->vehicle_maxSteerAngle();
    bool vehicle_isStanleyUsed = SettingsManager::instance()->vehicle_isStanleyUsed();
    double as_sideHillCompensation = SettingsManager::instance()->as_sideHillCompensation();

    //Check uturn first
    if (yt.isYouTurnTriggered && yt.DistanceFromYouTurnLine(pn))//do the pure pursuit from youTurn
    {
        //now substitute what it thinks are AB line values with auto turn values
        steerAngleAB = yt.steerAngleYT;
        distanceFromCurrentLinePivot = yt.distanceFromCurrentLine;

        goalPointAB = yt.goalPointYT;
        radiusPointAB.easting = yt.radiusPointYT.easting;
        radiusPointAB.northing = yt.radiusPointYT.northing;
        ppRadiusAB = yt.ppRadiusYT;

        CVehicle::instance()->modeTimeCounter = 0;
        CVehicle::instance()->set_modeActualXTE ( (distanceFromCurrentLinePivot));
    }

    //Stanley
    else if (vehicle_isStanleyUsed)
        Backend::instance()->gyd().StanleyGuidanceABLine(currentLinePtA, currentLinePtB, pivot, steer, isBtnAutoSteerOn, *CVehicle::instance(),*this, ahrs,yt);

    //Pure Pursuit
    else
    {
        //get the distance from currently active AB line
        //x2-x1
        dx = currentLinePtB.easting - currentLinePtA.easting;
        //z2-z1
        dy = currentLinePtB.northing - currentLinePtA.northing;

        //save a copy of dx,dy in youTurn
        yt.dxAB = dx; yt.dyAB = dy;

        //how far from current AB Line is fix
        distanceFromCurrentLinePivot = ((dy * pivot.easting) - (dx * pivot.northing) + (currentLinePtB.easting
                                                                                        * currentLinePtA.northing) - (currentLinePtB.northing * currentLinePtA.easting))
                                       / sqrt((dy * dy) + (dx * dx));

        //integral slider is set to 0
        if (purePursuitIntegralGain != 0 && !CVehicle::instance()->isReverse())
        {
            pivotDistanceError = distanceFromCurrentLinePivot * 0.2 + pivotDistanceError * 0.8;

            if (counter2++ > 4)
            {
                pivotDerivative = pivotDistanceError - pivotDistanceErrorLast;
                pivotDistanceErrorLast = pivotDistanceError;
                counter2 = 0;
                pivotDerivative *= 2;

                //limit the derivative
                //if (pivotDerivative > 0.03) pivotDerivative = 0.03;
                //if (pivotDerivative < -0.03) pivotDerivative = -0.03;
                //if (fabs(pivotDerivative) < 0.01) pivotDerivative = 0;
            }

            //pivotErrorTotal = pivotDistanceError + pivotDerivative;

            if (isBtnAutoSteerOn
                && fabs(pivotDerivative) < (0.1)
                && CVehicle::instance()->avgSpeed() > 2.5
                && !yt.isYouTurnTriggered)
            //&& fabs(pivotDistanceError) < 0.2)

            {
                //if over the line heading wrong way, rapidly decrease integral
                if ((inty < 0 && distanceFromCurrentLinePivot < 0) || (inty > 0 && distanceFromCurrentLinePivot > 0))
                {
                    inty += pivotDistanceError * purePursuitIntegralGain * -0.04;
                }
                else
                {
                    if (fabs(distanceFromCurrentLinePivot) > 0.02)
                    {
                        inty += pivotDistanceError * purePursuitIntegralGain * -0.02;
                        if (inty > 0.2) inty = 0.2;
                        else if (inty < -0.2) inty = -0.2;
                    }
                }
            }
            else inty *= 0.95;
        }
        else inty = 0;

        //Subtract the two headings, if > 1.57 its going the opposite heading as refAB
        abFixHeadingDelta = (fabs(CVehicle::instance()->fixHeading() - abHeading));
        if (abFixHeadingDelta >= M_PI) abFixHeadingDelta = fabs(abFixHeadingDelta - glm::twoPI);

        // ** Pure pursuit ** - calc point on ABLine closest to current position
        double U = (((pivot.easting - currentLinePtA.easting) * dx)
                    + ((pivot.northing - currentLinePtA.northing) * dy))
                   / ((dx * dx) + (dy * dy));

        //point on AB line closest to pivot axle point
        rEastAB = currentLinePtA.easting + (U * dx);
        rNorthAB = currentLinePtA.northing + (U * dy);

        //update base on autosteer settings and distance from line
        double goalPointDistance = CVehicle::instance()->UpdateGoalPointDistance();

        if (CVehicle::instance()->isReverse() != isHeadingSameWay)
        {
            goalPointAB.easting = rEastAB + (sin(abHeading) * goalPointDistance);
            goalPointAB.northing = rNorthAB + (cos(abHeading) * goalPointDistance);
        }
        else
        {
            goalPointAB.easting = rEastAB - (sin(abHeading) * goalPointDistance);
            goalPointAB.northing = rNorthAB - (cos(abHeading) * goalPointDistance);
        }

        //calc "D" the distance from pivot axle to lookahead point
        double goalPointDistanceDSquared
            = glm::DistanceSquared(goalPointAB.northing, goalPointAB.easting, pivot.northing, pivot.easting);

        //calculate the the new x in local coordinates and steering angle degrees based on wheelbase
        double localHeading;

        if (isHeadingSameWay) localHeading = glm::twoPI - CVehicle::instance()->fixHeading() + inty;
        else localHeading = glm::twoPI - CVehicle::instance()->fixHeading() - inty;

        ppRadiusAB = goalPointDistanceDSquared / (2 * (((goalPointAB.easting - pivot.easting) * cos(localHeading))
                                                       + ((goalPointAB.northing - pivot.northing) * sin(localHeading))));

        steerAngleAB = glm::toDegrees(atan(2 * (((goalPointAB.easting - pivot.easting) * cos(localHeading))
                                                    + ((goalPointAB.northing - pivot.northing) * sin(localHeading))) * wheelBase
                                               / goalPointDistanceDSquared));

        if (ahrs.imuRoll != 88888)
            steerAngleAB += ahrs.imuRoll * -as_sideHillCompensation; /*mf.gyd.sideHillCompFactor;*/

        //steerAngleAB *= 1.4;

        if (steerAngleAB < -maxSteerAngle) steerAngleAB = -maxSteerAngle;

        if (steerAngleAB > maxSteerAngle) steerAngleAB = maxSteerAngle;

        //limit circle size for display purpose
        if (ppRadiusAB < -500) ppRadiusAB = -500;
        if (ppRadiusAB > 500) ppRadiusAB = 500;

        radiusPointAB.easting = pivot.easting + (ppRadiusAB * cos(localHeading));
        radiusPointAB.northing = pivot.northing + (ppRadiusAB * sin(localHeading));

        //if (mf.isConstantContourOn)
        //{
        //    //angular velocity in rads/sec  = 2PI * m/sec * radians/meters

        //    //clamp the steering angle to not exceed safe angular velocity
        //    if famf.setAngVel) > 1000)
        //    {
        //        //mf.setAngVel = mf.setAngVel < 0 ? -mf.CVehicle::instance()->maxAngularVelocity : mf.CVehicle::instance()->maxAngularVelocity;
        //        mf.setAngVel = mf.setAngVel < 0 ? -1000 : 1000;
        //    }
        //}

        //distance is negative if on left, positive if on right
        if (!isHeadingSameWay)
            distanceFromCurrentLinePivot *= -1.0;

        //used for acquire/hold mode
        CVehicle::instance()->set_modeActualXTE ( (distanceFromCurrentLinePivot));

        double steerHeadingError = (pivot.heading - abHeading);
        //Fix the circular error
        if (steerHeadingError > M_PI)
            steerHeadingError -= M_PI;
        else if (steerHeadingError < -M_PI)
            steerHeadingError += M_PI;

        if (steerHeadingError > glm::PIBy2)
            steerHeadingError -= M_PI;
        else if (steerHeadingError < -glm::PIBy2)
            steerHeadingError += M_PI;

        CVehicle::instance()->set_modeActualHeadingError ( glm::toDegrees(steerHeadingError));

        //Convert to millimeters
        CVehicle::instance()->set_guidanceLineDistanceOff((short)glm::roundMidAwayFromZero(distanceFromCurrentLinePivot * 1000.0));
        CVehicle::instance()->guidanceLineSteerAngle = (short)(steerAngleAB * 100);
    }

    //mf.setAngVel = 0.277777 * mf.avgSpeed * (Math.Tan(glm::toRadians(steerAngleAB))) / mf.CVehicle::instance()->wheelbase;
    //mf.setAngVel = glm::toDegrees(mf.setAngVel);
}
void CABLine::BuildTram(const CTrk &track, CBoundary &bnd, CTram &tram)
{
    double tramWidth = SettingsManager::instance()->tram_width();
    double halfWheelTrack = SettingsManager::instance()->vehicle_trackWidth() * 0.5;
    int tram_passes = SettingsManager::instance()->tram_passes();

    if (tram.generateMode != 1)
    {
        tram.BuildTramBnd(bnd);
    }
    else
    {
        tram.tramBndOuterArr.clear();
        tram.tramBndInnerArr.clear();
    }

    tram.tramList.clear();
    tram.tramArr->clear();

    if (tram.generateMode == 2) {
        return;
    }

    QVector<Vec2> tramRef;

    bool isBndExist = bnd.bndList.count() != 0;

    abHeading = track.heading;

    // endPtA / endPtB are only filled in by BuildCurrentABLineList(), i.e. by
    // the guidance loop, and they are not persisted in the track file.  Right
    // after loading a field they are still (0,0), which makes len == 0,
    // tramRef empty and every generated tram line come out with zero points -
    // only the boundary rings survive.  Recompute them from the stored A/B
    // points, the same way FormTram.cs btnSwapAB_Click() does.  Done on local
    // copies: the incoming CTrk is const.
    const Vec2 endPtA(track.ptA.easting - (sin(abHeading) * abLength),
                      track.ptA.northing - (cos(abHeading) * abLength));
    const Vec2 endPtB(track.ptB.easting + (sin(abHeading) * abLength),
                      track.ptB.northing + (cos(abHeading) * abLength));

    double hsin = sin(abHeading);
    double hcos = cos(abHeading);

    double len = glm::Distance(endPtA, endPtB);
    //divide up the AB line into segments
    Vec2 P1;
    for (int i = 0; i < (int)len; i += 4)
    {
        P1.easting = (hsin * i) + endPtA.easting;
        P1.northing = (hcos * i) + endPtA.northing;
        tramRef.append(P1);
    }

    //create list of list of points of triangle strip of AB Highlight
    double headingCalc = abHeading + glm::PIBy2;
    hsin = sin(headingCalc);
    hcos = cos(headingCalc);

    tram.tramList.clear();
    tram.tramArr->clear();

    //no boundary starts on first pass
    int cntr = 0;
    if (isBndExist)
    {
        if (tram.generateMode == 1)
            cntr = 0;
        else
            cntr = 1;
    }

    double widd = 0;

    // The fence is tested once per generated tram point (passes x ref points),
    // so compute its bounding box a single time here instead of per point.
    // CABLine::BuildTram is called synchronously from the tram editor, and the
    // unguarded version took 150-400 ms on a normal field, which froze the UI.
    const glm::PolygonBounds fenceBounds =
        isBndExist ? glm::PolygonBoundsOf(bnd.bndList[0].fenceLineEar)
                   : glm::PolygonBounds();

    for (int i = cntr; i < tram_passes; i++)
    {
        tram.tramArr = QSharedPointer<QVector<Vec2>>(new QVector<Vec2>());
        tram.tramList.append(tram.tramArr);

        // CABLine.cs: widd = tramWidth * 0.5 - halfWheelTrack; widd += tramWidth * i
        // The tool half width is deliberately NOT part of the offset - the
        // original derives the tram track from the tool tram pattern only.  A
        // - tool_halfWidth term here shifts every line sideways, which puts the
        // wheel-track indicators (sampled at halfWheelTrack from the tool edge)
        // off the lines.
        widd = (tramWidth * 0.5) - halfWheelTrack;
        widd += (tramWidth * i);

        for (int j = 0; j < tramRef.count(); j++)
        {
            P1.easting = hsin * widd + tramRef[j].easting;
            P1.northing = (hcos * widd) + tramRef[j].northing;

            if (!isBndExist || glm::IsPointInPolygon(bnd.bndList[0].fenceLineEar, fenceBounds, P1))
            {
                tram.tramArr->append(P1);
            }
        }
    }

    for (int i = cntr; i < tram_passes; i++)
    {
        tram.tramArr = QSharedPointer<QVector<Vec2>>(new QVector<Vec2>());
        tram.tramList.append(tram.tramArr);

        // CABLine.cs: widd = tramWidth * 0.5 + halfWheelTrack; widd += tramWidth * i
        widd = (tramWidth * 0.5) + halfWheelTrack;
        widd += (tramWidth * i);

        for (int j = 0; j < tramRef.count(); j++)
        {
            P1.easting = (hsin * widd) + tramRef[j].easting;
            P1.northing = (hcos * widd) + tramRef[j].northing;

            if (!isBndExist || glm::IsPointInPolygon(bnd.bndList[0].fenceLineEar, fenceBounds, P1))
            {
                tram.tramArr->append(P1);
            }
        }
    }

    tramRef.clear();
    //outside tram

    if (bnd.bndList.count() == 0 || tram_passes != 0)
    {
        //return;
    }

}
