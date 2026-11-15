#include <limits>
#include <math.h>
#include <QFile>
#include <QApplication>
#include <QWidget>
#include <QLoggingCategory>
#include "cyouturn.h"
#include "classes/settingsmanager.h"
#include "qmlutil.h"
#include "cabline.h"
#include "cvehicle.h"
#include "cnmea.h"
#include "cboundary.h"
#include "ctrack.h"
#include "glm.h"
#include "cdubins.h"
#include "glutils.h"
#include "backend.h"
#include "backendaccess.h"
#include "mainwindowstate.h"
#include "boundaryinterface.h"
//#include "common.h"

Q_LOGGING_CATEGORY (cyouturn_log, "cyouturn.qtagopengps")
#define QDEBUG qDebug(cyouturn_log)

//constructor
CYouTurn::CYouTurn(QObject *parent) : QObject(parent)
{
    //how far before or after boundary line should turn happen
    loadSettings();
    isYouTurnRight = false;
}

void CYouTurn::loadSettings()
{
    uturnDistanceFromBoundary = SettingsManager::instance()->youturn_distanceFromBoundary();

    //how far before or after boundary line should turn happen
    youTurnStartOffset = SettingsManager::instance()->youturn_extensionLength();

    rowSkipsWidth = SettingsManager::instance()->youturn_skipWidth();
    Set_Alternate_skips();

    youTurnRadius = SettingsManager::instance()->youturn_radius();

    uTurnStyle = SettingsManager::instance()->youturn_style();

    uTurnSmoothing = SettingsManager::instance()->as_uTurnSmoothing();

}

//Finds the point where an AB Curve crosses the turn line
bool CYouTurn::BuildCurveDubinsYouTurn(bool isTurnLeft,
                                       const CBoundary &bnd,
                                       CTrack &trk,
                                       int secondsSinceStart
                                       )
{
    if (trk.idx() < 0 || trk.idx() >= trk.gArr.count()) return false;

    double tool_toolWidth = SettingsManager::instance()->vehicle_toolWidth();
    double tool_toolOffset = SettingsManager::instance()->vehicle_toolOffset();
    double tool_toolOverlap = SettingsManager::instance()->vehicle_toolOverlap();

    //TODO: is calculated many taimes after the priveous turn is complete
    //grab the vehicle widths and offsets
    double turnOffset = (tool_toolWidth - tool_toolOverlap) * rowSkipsWidth + (isYouTurnRight ? -tool_toolOffset * 2.0 : tool_toolOffset * 2.0); //AAA change isYouTurnRight to isTurnLeft
    pointSpacing = youTurnRadius * 0.1;

    if (uTurnStyle == 0)
    {
        //Albin turn
        if (turnOffset > (youTurnRadius * 2.0))
        {
            return CreateCurveWideTurn(isTurnLeft, bnd, trk, secondsSinceStart);
        }

        //Ohmega turn
        else
        {
            return CreateCurveOmegaTurn(isTurnLeft, bnd, trk, secondsSinceStart);
        }
    }
    else if (uTurnStyle == 1)
    {
        return (KStyleTurnCurve(isTurnLeft, trk,bnd));
    }

    //prgramming error if you got here
    return false;
}

bool CYouTurn::BuildABLineDubinsYouTurn(bool isTurnLeft,
                                        const CBoundary &bnd,
                                        CTrack &trk,
                                        int secondsSinceStart)
{
    if (trk.idx() < 0 || trk.idx() >= trk.gArr.count()) return false;

    double tool_toolWidth = SettingsManager::instance()->vehicle_toolWidth();
    double tool_toolOffset = SettingsManager::instance()->vehicle_toolOffset();
    double tool_toolOverlap = SettingsManager::instance()->vehicle_toolOverlap();

    // Phase 6.0.20: Direct FormGPS* access - type-safe, compile-time checked
    bool autoSteerOn = MainWindowState::instance()->isBtnAutoSteerOn();

    if (!autoSteerOn) trk.ABLine.isHeadingSameWay
            = M_PI - fabs(fabs(CVehicle::instance()->fixHeading() - trk.ABLine.abHeading) - M_PI) < glm::PIBy2;

    double turnOffset = (tool_toolWidth - tool_toolOverlap) * rowSkipsWidth
                        + (isYouTurnRight ? -tool_toolOffset * 2.0 : tool_toolOffset * 2.0);

    pointSpacing = youTurnRadius * 0.1;

    if (uTurnStyle == 0)
    {

        //Wide turn
        if (turnOffset > (youTurnRadius * 2.0))
        {
            return (CreateABWideTurn(isTurnLeft, bnd, trk, secondsSinceStart));
        }
        //Small turn
        else
        {
            return (CreateABOmegaTurn(isTurnLeft, bnd, trk));
        }
    }
    else if (uTurnStyle == 1)
    {
        return (KStyleTurnAB(isTurnLeft, trk.ABLine,bnd));
    }

    //prgramming error if you got here
    return false;
}

bool CYouTurn::CreateCurveOmegaTurn(bool isTurnLeft,
                                    const CBoundary &bnd,
                                    const CTrack &trk,
                                    int secondsSinceStart)
{
    double tool_toolWidth = SettingsManager::instance()->vehicle_toolWidth();
    double tool_toolOffset = SettingsManager::instance()->vehicle_toolOffset();
    double tool_toolOverlap = SettingsManager::instance()->vehicle_toolOverlap();

    // keep from making turns constantly - wait 1.5 seconds
    if (makeUTurnCounter < 4)
    {
        youTurnPhase = 0;
        return true;
    }

    // grab the vehicle widths and offsets
    double turnOffset = (tool_toolWidth - tool_toolOverlap) * rowSkipsWidth + (isYouTurnRight ? -tool_toolOffset * 2.0 : tool_toolOffset * 2.0);

    switch (youTurnPhase)
    {
    case 0: // find the crossing points
    {
        if (!FindCurveTurnPoint(trk.curve, bnd))
        {
            FailCreate(__LINE__);
            return false;
        }

        // save a copy
        inClosestTurnPt = CClose(closestTurnPt);

        ytList.clear();

        int count = trk.curve.isHeadingSameWay ? -1 : 1;
        int curveIndex = inClosestTurnPt.curveIndex;

        BoundaryInterface::instance()->set_isOutOfBounds(true);
        int stopIfWayOut = 0;

        double head = 0; // gives error since isnt updated

        while (BoundaryInterface::instance()->isOutOfBounds())
        {
            stopIfWayOut++;
            BoundaryInterface::instance()->set_isOutOfBounds(false);

            // creates half a circle starting at the crossing point
            ytList.clear();

            curveIndex += count;

            Vec3 currentPos = trk.curve.curList[curveIndex];

            if (!trk.curve.isHeadingSameWay) currentPos.heading += M_PI;
            if (currentPos.heading >= glm::twoPI) currentPos.heading -= glm::twoPI;
            head = currentPos.heading;

            CDubins dubYouTurnPath;
            CDubinsTurningRadius = youTurnRadius;

            // now we go the other way to turn round
            double invertHead = currentPos.heading - M_PI;
            if (invertHead <= -M_PI) invertHead += glm::twoPI;
            if (invertHead >= M_PI) invertHead -= glm::twoPI;

            Vec3 goal;

            // neat trick to not have to add pi/2
            if (isTurnLeft)
            {
                goal.easting = trk.curve.curList[curveIndex].easting + (cos(-invertHead) * turnOffset);
                goal.northing = trk.curve.curList[curveIndex].northing + (sin(-invertHead) * turnOffset);
            }
            else
            {
                goal.easting = trk.curve.curList[curveIndex].easting - (cos(-invertHead) * turnOffset);
                goal.northing = trk.curve.curList[curveIndex].northing - (sin(-invertHead) * turnOffset);
            }

            goal.heading = invertHead;

            // generate the turn points
            ytList = dubYouTurnPath.GenerateDubins(currentPos, goal);
            if (ytList.count() == 0)
            {
                FailCreate(__LINE__);
                return false;
            }

            if (stopIfWayOut == 300 || curveIndex < 1 || curveIndex > (trk.curve.curList.count() - 2))
            {
                // for some reason it doesn't go inside boundary
                FailCreate(__LINE__);
                return false;
            }

            for (int i = 0; i < ytList.count(); i++)
            {
                if (bnd.IsPointInsideTurnArea(ytList[i]) != 0)
                {
                    BoundaryInterface::instance()->set_isOutOfBounds(true);
                    break;
                }
            }
        }
        inClosestTurnPt.curveIndex = curveIndex;

        // too many points from Dubins - so cut
        double distance;
        int cnt = ytList.count();
        for (int i = 1; i < cnt - 2; i++)
        {
            distance = glm::DistanceSquared(ytList[i], ytList[i + 1]);
            if (distance < pointSpacing)
            {
                ytList.removeAt(i + 1);
                i--;
                cnt = ytList.count();
            }
        }

        // move the turn to exact at the turnline
        ytList = MoveTurnInsideTurnLine(ytList, head, false, false, bnd);
        if (ytList.count() == 0)
        {
            FailCreate(__LINE__);
            return false;
        }

        youTurnPhase = 1;
    }
    break;

    case 1:
    {
        // --- Replace BuildCurveCurrentList with BuildOffsetListSync ---
        double widthMinusOverlap = tool_toolWidth - tool_toolOverlap;

        // Determine offset sign: depends on isTurnLeft and isHeadingSameWay
        double rowSkipsSign = ((isTurnLeft != trk.curve.isHeadingSameWay) ? 1.0 : -1.0);
        // Same offset as the pass BuildCurveCurrentList makes after the turn,
        // where the heading is reversed (AOG: CYouTurn, BuildNewOffsetList call)
        double phase1Offset = widthMinusOverlap * (trk.curve.howManyPathsAway + rowSkipsWidth * rowSkipsSign)
                              + (trk.curve.isHeadingSameWay ? tool_toolOffset : -tool_toolOffset)
                              + trk.gArr[trk.idx()].nudgeDistance;
        double distAwayNext = phase1Offset + (0.5 * widthMinusOverlap);

        // Get fenceLineEar from boundary (used for clipping)
        QVector<Vec2> fenceLineEar;
        if (bnd.bndList.count() > 0)
            fenceLineEar = bnd.bndList[0].fenceLineEar;

        // Build the next curve synchronously with the computed offset
        const CTrk &trackRef = trk.gArr[trk.idx()];
        if (trackRef.curvePts.count() < 2)
        {
            FailCreate(__LINE__);
            return false;
        }

        nextCurve.curList = nextCurve.BuildOffsetListSync(distAwayNext, CTrk(trackRef), fenceLineEar);
        if (nextCurve.curList.count() == 0)
        {
            FailCreate(__LINE__);
            return false;
        }

        // Find exit point on turn line (match original C# CYouTurn.cs:393-414 - minimum distance)
        if (nextCurve.curList.count() > 1)
        {
            double dis = glm::DOUBLE_MAX;
            for (int i = 1; i < nextCurve.curList.count(); i++)
            {
                double newdis = glm::Distance(nextCurve.curList[i], ytList[ytList.count() - 1]);
                if (newdis < dis)
                {
                    dis = newdis;
                    if (trk.curve.isHeadingSameWay) outClosestTurnPt.curveIndex = i - 1;
                    else outClosestTurnPt.curveIndex = i;
                }
            }

            if (outClosestTurnPt.curveIndex >= 0)
            {
                outClosestTurnPt.closePt = nextCurve.curList[outClosestTurnPt.curveIndex];
                inClosestTurnPt.closePt = trk.curve.curList[inClosestTurnPt.curveIndex];

                if (!AddCurveSequenceLines(trk.curve, nextCurve)) return false;
            }
        }

        // fill in the gaps
        double distanc;

        int cnt4 = ytList.count();
        for (int i = 1; i < cnt4 - 2; i++)
        {
            int j = i + 1;
            if (j == cnt4 - 1) continue;
            distanc = glm::DistanceSquared(ytList[i], ytList[j]);
            if (distanc > 1)
            {
                Vec3 pointB = Vec3((ytList[i].easting + ytList[j].easting) / 2.0,
                                   (ytList[i].northing + ytList[j].northing) / 2.0, ytList[i].heading);

                ytList.insert(j, pointB);
                cnt4 = ytList.count();
                i--;
            }
        }

        // calculate the new points headings based on fore and aft of point - smoother turns
        QVector<Vec3> arr = ytList;
        cnt4 = ytList.count();
        cnt4 -= 2;
        ytList.clear();

        for (int i = 2; i < cnt4; i++)
        {
            Vec3 pt3 = arr[i];
            pt3.heading = atan2(arr[i + 1].easting - arr[i - 1].easting,
                                arr[i + 1].northing - arr[i - 1].northing);
            if (pt3.heading < 0) pt3.heading += glm::twoPI;
            ytList.append(pt3);
        }

        // check to close
        if (glm::Distance(ytList[0], CVehicle::instance()->pivotAxlePos) < 3)
        {
            FailCreate(__LINE__);
            return false;
        }

        BoundaryInterface::instance()->set_isOutOfBounds(false);
        youTurnPhase = 10;
        turnTooCloseTrigger = false;
        isTurnCreationTooClose = false;
        return true;
    }
    }
    return true;
}

bool CYouTurn::CreateCurveWideTurn(bool isTurnLeft,
                                   const CBoundary &bnd,
                                   CTrack &trk,
                                   int secondsSinceStart
                                   )
{
    double tool_toolWidth = SettingsManager::instance()->vehicle_toolWidth();
    double tool_toolOffset = SettingsManager::instance()->vehicle_toolOffset();
    double tool_toolOverlap = SettingsManager::instance()->vehicle_toolOverlap();

    // nextCurve is now a member variable to persist between phases

    //keep from making turns constantly - wait 1.5 seconds
    if (makeUTurnCounter < 4)
    {
        youTurnPhase = 0;
        return true;
    }

    //we are doing a wide turn
    double head = 0;
    int count = trk.curve.isHeadingSameWay ? -1 : 1;

    switch (youTurnPhase)
    {
    case 0:
    {
        //Create first semicircle
        if (!FindCurveTurnPoint(trk.curve,bnd))
        {
            //error
            FailCreate(__LINE__);
            return false;
        }

        inClosestTurnPt = CClose(closestTurnPt);
        startOfTurnPt = CClose(inClosestTurnPt);

        int stopIfWayOut = 0;
        BoundaryInterface::instance()->set_isOutOfBounds(true);

        while (BoundaryInterface::instance()->isOutOfBounds())
        {
            BoundaryInterface::instance()->set_isOutOfBounds(false);
            stopIfWayOut++;

            Vec3 currentPos = trk.curve.curList[inClosestTurnPt.curveIndex];

            head = currentPos.heading;
            if (!trk.curve.isHeadingSameWay) head += M_PI;
            if (head > glm::twoPI) head -= glm::twoPI;
            currentPos.heading = head;

            // creates half a circle starting at the crossing point
            ytList.clear();
            ytList.append(currentPos);

            //Taken from Dubbins
            while (fabs(head - currentPos.heading) < M_PI) //fabs?? David
            {
                //Update the position of the car
                currentPos.easting += pointSpacing * sin(currentPos.heading);
                currentPos.northing += pointSpacing * cos(currentPos.heading);

                //Which way are we turning?
                double turnParameter = isTurnLeft ? -1.0 : 1.0;

                //Update the heading
                currentPos.heading += (pointSpacing / youTurnRadius) * turnParameter;

                //Add the new coordinate to the path
                ytList.append(currentPos);
            }

            int cnt4 = ytList.count();
            if (cnt4 == 0)
            {
                FailCreate(__LINE__);
                return false;
            }

            //Are we out of bounds?
            for (int j = 0; j < cnt4; j += 2)
            {
                if (bnd.IsPointInsideTurnArea(ytList[j]) != 0)
                {
                    BoundaryInterface::instance()->set_isOutOfBounds(true);
                    break;
                }
            }

            //first check if not out of bounds, add a bit more to clear turn line, set to phase 2
            if (!BoundaryInterface::instance()->isOutOfBounds())
            {
                int ytListCountBefore = ytList.count();
                ytList = MoveTurnInsideTurnLine(ytList, head, true, false, bnd);
                if (ytList.count() == 0)
                {
                    FailCreate(__LINE__);
                    return false;
                }
                youTurnPhase = 1;
                return true;
            }

            if (stopIfWayOut == 300 || inClosestTurnPt.curveIndex < 1 || inClosestTurnPt.curveIndex > (trk.curve.curList.count() - 2))
            {
                //for some reason it doesn't go inside boundary
                FailCreate(__LINE__);
                return false;
            }

            //keep moving infield till pattern is all inside
            inClosestTurnPt.curveIndex = inClosestTurnPt.curveIndex + count;
            inClosestTurnPt.closePt = trk.curve.curList[inClosestTurnPt.curveIndex];


            //set the flag to Critical stop machine
            if (glm::Distance(ytList[0], CVehicle::instance()->pivotAxlePos) < 3)
            {
                FailCreate(__LINE__);
                return false;
            }
        }
        return false;
    }
    case 1:
    {
        //Takes the heading of the curve to create an imaginary point on the next line
        double headCurve = trk.curve.curList[trk.curve.currentLocationIndex].heading;
        if (!trk.curve.isHeadingSameWay) headCurve += M_PI;
        if (headCurve > glm::twoPI) headCurve -= glm::twoPI;

        double turnOffset = (tool_toolWidth - tool_toolOverlap) * rowSkipsWidth + (isYouTurnRight ? -tool_toolOffset * 2.0 : tool_toolOffset * 2.0); //change isYouTurnRight?

        // For curves, small offset (28m) causes BuildCurveCurrentList to find current pass instead of next.
        // Use large offset to guarantee reaching the next pass. Then reset.
        Vec2 tempguidanceLookPos = Vec2(CVehicle::instance()->guidanceLookPos.easting, CVehicle::instance()->guidanceLookPos.northing);
        double largeOffset = 300.0; // large enough to reach next pass regardless of row spacing

        if (!isTurnLeft)
        {
            CVehicle::instance()->guidanceLookPos.easting += (cos(headCurve) * largeOffset);
            CVehicle::instance()->guidanceLookPos.northing -= (sin(headCurve) * largeOffset);
        }
        else
        {
            CVehicle::instance()->guidanceLookPos.easting -= (cos(headCurve) * largeOffset);
            CVehicle::instance()->guidanceLookPos.northing += (sin(headCurve) * largeOffset);
        }

        //create the next line with this imaginary point
        const CTrk &trackRef = trk.gArr[trk.idx()];
        if (trackRef.curvePts.count() < 2)
        {
            FailCreate(__LINE__);
            return false;
        }

        // Compute distAway for the next pass directly, bypassing async BuildCurveCurrentList.
        // Reference: C# original uses mf.curve.BuildNewOffsetList(distAway, track) synchronously.
        double widthMinusOverlap = tool_toolWidth - tool_toolOverlap;

        // Same offset as the pass BuildCurveCurrentList makes after the turn,
        // where the heading is reversed (AOG: CYouTurn, BuildNewOffsetList call)
        // XOR logic: when isTurnLeft and isHeadingSameWay differ, use +rowSkipsWidth
        double rowSkipsSign = ((isTurnLeft != trk.curve.isHeadingSameWay) ? 1.0 : -1.0);
        double phase1Offset = widthMinusOverlap * (trk.curve.howManyPathsAway + rowSkipsWidth * rowSkipsSign)
                              + (trk.curve.isHeadingSameWay ? tool_toolOffset : -tool_toolOffset)
                              + trk.gArr[trk.idx()].nudgeDistance;
        double distAwayNext = phase1Offset;
        distAwayNext += (0.5 * widthMinusOverlap);

        QVector<Vec2> fenceLineEar;
        if (bnd.bndList.count() > 0)
            fenceLineEar = bnd.bndList[0].fenceLineEar;

        // Call synchronous BuildOffsetListSync (mirrors C# mf.curve.BuildNewOffsetList)
        nextCurve.curList = nextCurve.BuildOffsetListSync(distAwayNext, CTrk(trackRef), fenceLineEar);
        if (nextCurve.curList.count() > 0) {
            if (nextCurve.curList.count() > 1)
                qCDebug(cyouturn_log) << "PHASE 1: nextCurve last point:" << nextCurve.curList[nextCurve.curList.count()-1].easting << nextCurve.curList[nextCurve.curList.count()-1].northing;
        }

        CVehicle::instance()->guidanceLookPos = tempguidanceLookPos;


        //going with or against boundary?
        bool isTurnLineSameWay = true;
        double headingDifference = fabs(inClosestTurnPt.turnLineHeading - ytList[ytList.count() - 1].heading);
        if (headingDifference > glm::PIBy2 && headingDifference < 3 * glm::PIBy2) isTurnLineSameWay = false;

        if (!FindCurveOutTurnPoint(trk.curve, nextCurve, startOfTurnPt, isTurnLineSameWay,bnd))
        {
            //error
            FailCreate(__LINE__);
            return false;
        }
        outClosestTurnPt = CClose(closestTurnPt);

        //move the turn inside of turnline with help from the crossingCurvePoints
        BoundaryInterface::instance()->set_isOutOfBounds(true);
        int loopCount = 0;
        while (BoundaryInterface::instance()->isOutOfBounds())
        {
            loopCount++;
            BoundaryInterface::instance()->set_isOutOfBounds(false);

            if (outClosestTurnPt.curveIndex < 0 || outClosestTurnPt.curveIndex >= nextCurve.curList.count())
            {
                FailCreate(__LINE__);
                return false;
            }

            Vec3 currentPos = nextCurve.curList[outClosestTurnPt.curveIndex];

            head = currentPos.heading;
            if ((!trk.curve.isHeadingSameWay && !isOutSameCurve) || (trk.curve.isHeadingSameWay && isOutSameCurve)) head += M_PI;
            if (head > glm::twoPI) head -= glm::twoPI;
            currentPos.heading = head;

            // creates half a circle starting at the crossing point
            ytList2.clear();
            ytList2.append(currentPos);

            //Taken from Dubbins
            int semicirclePts = 0;
            while (fabs(head - currentPos.heading) < M_PI)
            {
                semicirclePts++;
                //Update the position of the car
                currentPos.easting += pointSpacing * sin(currentPos.heading);
                currentPos.northing += pointSpacing * cos(currentPos.heading);

                //Which way are we turning?
                double turnParameter = isTurnLeft ? 1.0 : -1.0;

                //Update the heading
                currentPos.heading += (pointSpacing / youTurnRadius) * turnParameter;

                //Add the new coordinate to the path
                ytList2.append(currentPos);
            }

            int cnt3 = ytList2.count();
            if (cnt3 == 0)
            {
                FailCreate(__LINE__);
                return false;
            }

            //Are we out of bounds?
            int outOfBoundsCount = 0;
            for (int j = 0; j < cnt3; j += 2)
            {
                if (bnd.IsPointInsideTurnArea(ytList2[j]) != 0)
                {
                    outOfBoundsCount++;
                    BoundaryInterface::instance()->set_isOutOfBounds(true);
                    //break;
                }
            }

            //first check if not out of bounds, add a bit more to clear turn line, set to phase 2
            if (!BoundaryInterface::instance()->isOutOfBounds())
            {
                int ytList2CountBefore = ytList2.count();
                ytList2 = MoveTurnInsideTurnLine(ytList2, head, true, true, bnd);

                if (ytList2.count() == 0)
                {
                    FailCreate(__LINE__);
                    return false;
                }

                youTurnPhase = 2;
                return true;
            }

            if (outClosestTurnPt.curveIndex < 1 || outClosestTurnPt.curveIndex > (nextCurve.curList.count() - 2))
            {
                //for some reason it doesn't go inside boundary
                FailCreate(__LINE__);
                return false;
            }

            //keep moving infield till pattern is all inside
            if (!isOutSameCurve) outClosestTurnPt.curveIndex = outClosestTurnPt.curveIndex + count;
            else outClosestTurnPt.curveIndex = outClosestTurnPt.curveIndex - count;
            qCDebug(cyouturn_log) << "PHASE 1: after increment, new curveIndex:" << outClosestTurnPt.curveIndex;

            if (outClosestTurnPt.curveIndex < 0 || outClosestTurnPt.curveIndex >= nextCurve.curList.count())
            {
                FailCreate(__LINE__);
                return false;
            }

            outClosestTurnPt.closePt = nextCurve.curList[outClosestTurnPt.curveIndex];

        }
        return false;
    }

    case 2:
    {
        //Bind the two turns together
        int cnt1 = ytList.count();
        int cnt2 = ytList2.count();

        //Find if the turn goes same way as turnline heading
        bool isFirstTurnLineSameWay = true;
        double firstHeadingDifference = fabs(inClosestTurnPt.turnLineHeading - ytList[ytList.count() - 1].heading);
        if (firstHeadingDifference > glm::PIBy2 && firstHeadingDifference < 3 * glm::PIBy2) isFirstTurnLineSameWay = false;

        //finds out start and goal point along the tunline
        FindInnerTurnPoints(ytList[cnt1 - 1], ytList[0].heading, inClosestTurnPt, isFirstTurnLineSameWay, bnd);
        CClose startClosestTurnPt = CClose(closestTurnPt);

        FindInnerTurnPoints(ytList2[cnt2 - 1], ytList2[0].heading + M_PI, outClosestTurnPt, !isFirstTurnLineSameWay, bnd);
        CClose goalClosestTurnPt = CClose(closestTurnPt);

        //we have 2 different turnLine crossings
        if (startClosestTurnPt.turnLineNum != goalClosestTurnPt.turnLineNum)
        {
            FailCreate(__LINE__);
            return false;
        }

        //segment index is the "A" of the segment. segmentIndex+1 would be the "B"
        //is in and out on same segment? so only 1 segment
        if (startClosestTurnPt.turnLineIndex == goalClosestTurnPt.turnLineIndex)
        {
            for (int a = cnt2 - 1; a >= 0; a--)
            {
                ytList.append(Vec3(ytList2[a]));
            }
        }
        else
        {
            //mulitple segments
            Vec3 tPoint;
            int turnCount = bnd.bndList[startClosestTurnPt.turnLineNum].turnLine.count();

            //how many points from turnline do we add
            int loops = fabs(startClosestTurnPt.turnLineIndex - goalClosestTurnPt.turnLineIndex);

            //are we crossing a border?
            if (loops > (bnd.bndList[startClosestTurnPt.turnLineNum].turnLine.count() / 2))
            {
                if (startClosestTurnPt.turnLineIndex < goalClosestTurnPt.turnLineIndex)
                {
                    loops = (turnCount - goalClosestTurnPt.turnLineIndex) + startClosestTurnPt.turnLineIndex;
                }
                else
                {
                    loops = (turnCount - startClosestTurnPt.turnLineIndex) + goalClosestTurnPt.turnLineIndex;
                }
            }

            //count up - start with B which is next A
            if (isFirstTurnLineSameWay)
            {
                for (int i = 0; i < loops; i++)
                {
                    if ((startClosestTurnPt.turnLineIndex + 1) >= turnCount) startClosestTurnPt.turnLineIndex = -1;

                    tPoint = bnd.bndList[startClosestTurnPt.turnLineNum].turnLine[startClosestTurnPt.turnLineIndex + 1];
                    startClosestTurnPt.turnLineIndex++;
                    if (startClosestTurnPt.turnLineIndex >= turnCount)
                        startClosestTurnPt.turnLineIndex = 0;
                    ytList.append(tPoint);
                }
            }
            else //count down = start with A
            {
                for (int i = 0; i < loops; i++)
                {
                    tPoint = bnd.bndList[startClosestTurnPt.turnLineNum].turnLine[startClosestTurnPt.turnLineIndex];
                    startClosestTurnPt.turnLineIndex--;
                    if (startClosestTurnPt.turnLineIndex == -1)
                        startClosestTurnPt.turnLineIndex = turnCount - 1;
                    ytList.append(tPoint);
                }
            }

            //add the out from ytList2
            for (int a = cnt2 - 1; a >= 0; a--)
            {
                ytList.append(ytList2[a]);
            }
        }

        if (!AddCurveSequenceLines(trk.curve, nextCurve)) return false;

        //fill in the gaps
        double distance;

        int cnt = ytList.count();
        for (int i = 1; i < cnt - 2; i++)
        {
            int j = i + 1;
            if (j == cnt - 1) continue;
            distance = glm::DistanceSquared(ytList[i], ytList[j]);
            if (distance > 1)
            {
                Vec3 pointB = Vec3((ytList[i].easting + ytList[j].easting) / 2.0,
                                   (ytList[i].northing + ytList[j].northing) / 2.0, ytList[i].heading);

                ytList.insert(j, pointB);
                cnt = ytList.count();
                i--;
            }
        }

        //calculate the new points headings based on fore and aft of point - smoother turns
        cnt = ytList.count();
        QVector<Vec3> arr = ytList;
        cnt -= 2;
        ytList.clear();

        for (int i = 2; i < cnt; i++)
        {
            Vec3 pt3 = arr[i];
            pt3.heading = atan2(arr[i + 1].easting - arr[i - 1].easting,
                                arr[i + 1].northing - arr[i - 1].northing);
            if (pt3.heading < 0) pt3.heading += glm::twoPI;
            ytList.append(pt3);
        }

        //check to close
        if (glm::Distance(ytList[0], CVehicle::instance()->pivotAxlePos) < 3)
        {
            FailCreate(__LINE__);
            return false;
        }

        //are we continuing the same way?
        isGoingStraightThrough = M_PI - fabs(fabs(ytList[ytList.count() - 2].heading - ytList[1].heading) - M_PI) < glm::PIBy2;
        ytList2.clear();
        BoundaryInterface::instance()->set_isOutOfBounds(false);
        youTurnPhase = 10;
        turnTooCloseTrigger = false;
        isTurnCreationTooClose = false;
        return true;
    }
    }

    // just in case
    return false;
}

bool CYouTurn::CreateABOmegaTurn(bool isTurnLeft,
                                 const CBoundary &bnd,
                                 const CTrack &trk)
{
    double tool_toolWidth = SettingsManager::instance()->vehicle_toolWidth();
    double tool_toolOffset = SettingsManager::instance()->vehicle_toolOffset();
    double tool_toolOverlap = SettingsManager::instance()->vehicle_toolOverlap();

    //keep from making turns constantly - wait 1.5 seconds
    if (makeUTurnCounter < 4)
    {
        youTurnPhase = 0;
        return true;
    }

    double head = trk.ABLine.abHeading;
    if (!trk.ABLine.isHeadingSameWay) head += M_PI;
    if (head >= glm::twoPI) head -= glm::twoPI;

    //we are doing an omega turn
    switch (youTurnPhase)
    {
    case 0:
    {
        //how far are we from any turn boundary
        FindABTurnPoint(Vec3(trk.ABLine.rEastAB, trk.ABLine.rNorthAB, head), trk.ABLine, bnd);

        //or did we lose the turnLine - we are on the highway cuz we left the outer/inner turn boundary
        if (closestTurnPt.turnLineIndex != -1)
        {
            //calculate the distance to the turnline
            CVehicle::instance()->distancePivotToTurnLine = glm::Distance(CVehicle::instance()->pivotAxlePos, closestTurnPt.closePt);
        }
        else
        {
            //Full emergency stop code goes here, it thinks its auto turn, but its not!
            FailCreate(__LINE__);
            return false;
        }
        inClosestTurnPt = CClose(closestTurnPt);

        CDubins dubYouTurnPath = CDubins();
        CDubinsTurningRadius = youTurnRadius;

        //grab the vehicle widths and offsets
        double turnOffset = (tool_toolWidth - tool_toolOverlap) * rowSkipsWidth + (isYouTurnRight ? -tool_toolOffset * 2.0 : tool_toolOffset * 2.0);

        Vec3 start = inClosestTurnPt.closePt;
        start.heading = head;

        Vec3 goal = start;

        //now we go the other way to turn round
        double invertedHead = head - M_PI;
        if (invertedHead < 0) invertedHead += glm::twoPI;
        if (invertedHead > glm::twoPI) invertedHead -= glm::twoPI;

        if (isTurnLeft)
        {
            goal.easting = goal.easting + (cos(-invertedHead) * turnOffset);
            goal.northing = goal.northing + (sin(-invertedHead) * turnOffset);
        }
        else
        {
            goal.easting = goal.easting - (cos(-invertedHead) * turnOffset);
            goal.northing = goal.northing - (sin(-invertedHead) * turnOffset);
        }

        goal.heading = invertedHead;

        //generate the turn points
        ytList = dubYouTurnPath.GenerateDubins(start, goal);
        BoundaryInterface::instance()->set_isOutOfBounds(true);

        if (ytList.count() == 0)
        {
            FailCreate(__LINE__);
            return false;
        }

        // Check if all points are inside boundary
        bool allInside = true;
        for (const auto& pt : ytList)
        {
            if (bnd.IsPointInsideTurnArea(pt) != 0) // 0 = inside
            {
                allInside = false;
                break;
            }
        }

        if (!allInside)
        {
            // If not all points are inside, apply MoveTurnInsideTurnLine immediately
            ytList = MoveTurnInsideTurnLine(ytList, head, false, false, bnd);

            if (ytList.count() == 0)
            {
                FailCreate(__LINE__);
                return false;
            }
        }

        youTurnPhase = 1;

        double distance;

        int cnt = ytList.count();
        for (int i = 1; i < cnt - 2; i++)
        {
            distance = glm::DistanceSquared(ytList[i], ytList[i + 1]);
            if (distance < pointSpacing)
            {
                ytList.removeAt(i + 1);
                i--;
                cnt = ytList.count();
            }
        }

        return true;
    }
    case 1:
    {
        //move out
        ytList = MoveTurnInsideTurnLine(ytList, head, false, false, bnd);

        if (ytList.count() == 0)
        {
            FailCreate(__LINE__);
            return false;
        }

        BoundaryInterface::instance()->set_isOutOfBounds(false);
        youTurnPhase = 10;
        turnTooCloseTrigger = false;
        isTurnCreationTooClose = false;

        if (!AddABSequenceLines(trk.ABLine)) return false;

        return true;
    }
    }

    return true;
}

bool CYouTurn::CreateABWideTurn(bool isTurnLeft,
                                const CBoundary &bnd,
                                CTrack &trk,
                                int secondsSinceStart)
{
    double tool_width = SettingsManager::instance()->vehicle_toolWidth();
    double tool_offset = SettingsManager::instance()->vehicle_toolOffset();
    double tool_overlap = SettingsManager::instance()->vehicle_toolOverlap();

    //keep from making turns constantly - wait 1.5 seconds
    if (makeUTurnCounter < 4)
    {
        youTurnPhase = 0;
        return true;
    }

    // Phase 6.0.20: Direct FormGPS* access - type-safe, compile-time checked
    bool autoSteerOn2 = MainWindowState::instance()->isBtnAutoSteerOn();

    if (!autoSteerOn2) trk.ABLine.isHeadingSameWay
            = M_PI - fabs(fabs(CVehicle::instance()->fixHeading() - trk.ABLine.abHeading) - M_PI) < glm::PIBy2;

    double head = trk.ABLine.abHeading;
    if (!trk.ABLine.isHeadingSameWay) head += M_PI;
    if (head >= glm::twoPI) head -= glm::twoPI;


    //step 1 turn in to the turnline
    switch (youTurnPhase)
    {
    case 0:
    {
        //grab the pure pursuit point right on ABLine
        Vec3 onPurePoint = Vec3(trk.ABLine.rEastAB, trk.ABLine.rNorthAB, 0);

        //how far are we from any turn boundary
        FindABTurnPoint(onPurePoint, trk.ABLine, bnd);

        //save a copy for first point
        inClosestTurnPt = CClose(closestTurnPt);
        startOfTurnPt = CClose(closestTurnPt);

        //already no turnline
        if (inClosestTurnPt.turnLineIndex == -1)
        {
            FailCreate(__LINE__);
            return false;
        }

        //creates half a circle starting at the crossing point
        ytList.clear();
        Vec3 currentPos = Vec3(inClosestTurnPt.closePt.easting, inClosestTurnPt.closePt.northing, head);
        ytList.append(currentPos);

        //Taken from Dubbins
        while (fabs(head - currentPos.heading) < M_PI)
        {
            //Update the position of the car
            currentPos.easting += pointSpacing * sin(currentPos.heading);
            currentPos.northing += pointSpacing * cos(currentPos.heading);

            //Which way are we turning?
            double turnParameter = isTurnLeft ? -1.0 : 1.0;

            //Update the heading
            currentPos.heading += (pointSpacing / youTurnRadius) * turnParameter;

            //Add the new coordinate to the path
            ytList.append(currentPos);
        }

        //move the half circle to tangent the turnline
        BoundaryInterface::instance()->set_isOutOfBounds(true);
        ytList = MoveTurnInsideTurnLine(ytList, head, true, false, bnd);

        //if it couldn't be done this will trigger
        if (ytList.count() == 0)
        {
            FailCreate(__LINE__);
            return false;
        }

        CVehicle::instance()->distancePivotToTurnLine = glm::Distance(ytList[0], CVehicle::instance()->pivotAxlePos);

        youTurnPhase = 1;
        return true;
    }

    case 1:
    {
        //we move the turnline crossing point perpenicualar out from the ABline
        double turnOffset = (tool_width - tool_overlap) * rowSkipsWidth + (isYouTurnRight ? -tool_offset * 2.0 : tool_offset * 2.0);
        Vec2 tempguidanceLookPos = Vec2(CVehicle::instance()->guidanceLookPos.easting, CVehicle::instance()->guidanceLookPos.northing);

        if (!isTurnLeft)
        {
            //creates an imaginary curveline
            CVehicle::instance()->guidanceLookPos.easting += (cos(head) * turnOffset);
            CVehicle::instance()->guidanceLookPos.northing -= (sin(head) * turnOffset);
        }
        else
        {
            CVehicle::instance()->guidanceLookPos.easting -= (cos(head) * turnOffset);
            CVehicle::instance()->guidanceLookPos.northing += (sin(head) * turnOffset);
        }

        CABLine nextLine;
        nextLine.BuildCurrentABLineList(CVehicle::instance()->pivotAxlePos,secondsSinceStart,trk.gArr[trk.idx()],*this,*CVehicle::instance());
        CVehicle::instance()->guidanceLookPos = tempguidanceLookPos;

        //going with or against boundary?
        bool isTurnLineSameWay = true;
        double headingDifference = fabs(startOfTurnPt.closePt.heading - ytList[ytList.count() - 1].heading);
        if (headingDifference > glm::PIBy2 && headingDifference < 3 * glm::PIBy2) isTurnLineSameWay = false;

        if (!FindABOutTurnPoint(trk.ABLine, nextLine, inClosestTurnPt, isTurnLineSameWay, trk.ABLine, bnd))
        {
            //error
            FailCreate(__LINE__);
            return false;
        }
        outClosestTurnPt = closestTurnPt;

        Vec3 pointPos = Vec3(outClosestTurnPt.closePt.easting, outClosestTurnPt.closePt.northing, 0);
        double headie;
        if (!isOutSameCurve)
        {
            headie = head;
        }
        else
        {
            headie = head + M_PI;
            if (headie >= glm::twoPI) headie -= glm::twoPI;
        }
        pointPos.heading = headie;

        //step 3 create half cirkle in new list
        ytList2.clear();
        ytList2.append(pointPos);

        //Taken from Dubbins
        while (fabs(headie - pointPos.heading) < M_PI)
        {
            //Update the position of the car
            pointPos.easting += pointSpacing * sin(pointPos.heading);
            pointPos.northing += pointSpacing * cos(pointPos.heading);

            //Which way are we turning?
            double turnParameter = isTurnLeft ? 1.0 : -1.0;

            //Update the heading
            pointPos.heading += (pointSpacing / youTurnRadius) * turnParameter;

            //Add the new coordinate to the path
            ytList2.append(pointPos);
        }

        //move the half circle to tangent the turnline
        BoundaryInterface::instance()->set_isOutOfBounds(true);
        ytList2 = MoveTurnInsideTurnLine(ytList2, headie, true, true, bnd);

        if (ytList2.count() == 0)
        {
            FailCreate(__LINE__);
            return false;
        }

        youTurnPhase = 2;
        return true;
    }

    case 2:
    {
        int cnt1 = ytList.count();
        int cnt2 = ytList2.count();

        if (cnt1 == 0 || cnt2 == 0)
        {
            FailCreate(__LINE__);
            return false;
        }

        //Find if the turn goes same way as turnline heading
        bool isFirstTurnLineSameWay = true;
        double firstHeadingDifference = fabs(inClosestTurnPt.turnLineHeading - ytList[ytList.count() - 1].heading);

        if (firstHeadingDifference > glm::PIBy2 && firstHeadingDifference < 3 * glm::PIBy2) isFirstTurnLineSameWay = false;

        //finds out start and goal point along the tunline
        FindInnerTurnPoints(ytList[cnt1 - 1], ytList[0].heading, inClosestTurnPt, isFirstTurnLineSameWay, bnd);
        CClose startClosestTurnPt = CClose(closestTurnPt);

        FindInnerTurnPoints(ytList2[cnt2 - 1], ytList2[0].heading + M_PI, outClosestTurnPt, !isFirstTurnLineSameWay, bnd);
        CClose goalClosestTurnPt = CClose(closestTurnPt);

        //we have 2 different turnLine crossings
        if (startClosestTurnPt.turnLineNum != goalClosestTurnPt.turnLineNum)
        {
            FailCreate(__LINE__);
            return false;
        }

        //is in and out on same segment? so only 1 segment
        if (startClosestTurnPt.turnLineIndex == goalClosestTurnPt.turnLineIndex)
        {
            for (int a = cnt2 - 1; a >= 0; a--)
            {
                ytList.append(Vec3(ytList2[a]));
            }

        }
        else
        {
            //multiple segments
            Vec3 tPoint;
            int turnCount = bnd.bndList[startClosestTurnPt.turnLineNum].turnLine.count();

            //how many points from turnline do we add
            int loops = fabs(startClosestTurnPt.turnLineIndex - goalClosestTurnPt.turnLineIndex);

            //TODO: Generates error if trying to go around more than half of something...... Do we ever?
            //are we crossing a border?
            if (loops > (bnd.bndList[startClosestTurnPt.turnLineNum].turnLine.count() / 2))
            {
                if (startClosestTurnPt.turnLineIndex < goalClosestTurnPt.turnLineIndex)
                {
                    loops = (turnCount - goalClosestTurnPt.turnLineIndex) + startClosestTurnPt.turnLineIndex;
                }
                else
                {
                    loops = (turnCount - startClosestTurnPt.turnLineIndex) + goalClosestTurnPt.turnLineIndex;
                }
            }

            //count up - start with B which is next A
            if (isFirstTurnLineSameWay)
            {
                for (int i = 0; i < loops; i++)
                {
                    if ((startClosestTurnPt.turnLineIndex + 1) >= turnCount) startClosestTurnPt.turnLineIndex = -1;

                    tPoint = bnd.bndList[startClosestTurnPt.turnLineNum].turnLine[startClosestTurnPt.turnLineIndex + 1];
                    startClosestTurnPt.turnLineIndex++;
                    if (startClosestTurnPt.turnLineIndex >= turnCount)
                        startClosestTurnPt.turnLineIndex = 0;
                    ytList.append(tPoint);
                }
            }
            else //count down = start with A
            {
                for (int i = 0; i < loops; i++)
                {
                    tPoint = bnd.bndList[startClosestTurnPt.turnLineNum].turnLine[startClosestTurnPt.turnLineIndex];
                    startClosestTurnPt.turnLineIndex--;
                    if (startClosestTurnPt.turnLineIndex == -1)
                        startClosestTurnPt.turnLineIndex = turnCount - 1;
                    ytList.append(tPoint);
                }
            }

            //add the out from ytList2
            for (int a = cnt2 - 1; a >= 0; a--)
            {
                ytList.append(ytList2[a]);
            }
        }

        //fill in the gaps
        double distance;

        int cnt = ytList.count();
        for (int i = 1; i < cnt - 2; i++)
        {
            int j = i + 1;
            if (j == cnt - 1) continue;
            distance = glm::DistanceSquared(ytList[i], ytList[j]);
            if (distance > 1)
            {
                Vec3 pointB = Vec3((ytList[i].easting + ytList[j].easting) / 2.0,
                                   (ytList[i].northing + ytList[j].northing) / 2.0, ytList[i].heading);

                ytList.insert(j, pointB);
                cnt = ytList.count();
                i--;
            }
        }

        //calculate the new points headings based on fore and aft of point - smoother turns
        QVector<Vec3> arr = ytList;
        cnt = ytList.count();
        cnt -= 2;
        ytList.clear();

        for (int i = 2; i < cnt; i++)
        {
            Vec3 pt3(arr[i]);
            pt3.heading = atan2(arr[i + 1].easting - arr[i - 1].easting,
                                     arr[i + 1].northing - arr[i - 1].northing);
            if (pt3.heading < 0) pt3.heading += glm::twoPI;
            ytList.append(pt3);
        }

        //AddABSequenceLines
        //check to close
        if (glm::Distance(ytList[0], CVehicle::instance()->pivotAxlePos) < 3)
        {
            FailCreate(__LINE__);
            return false;
        }

        //are we continuing the same way?
        isGoingStraightThrough = M_PI - fabs(fabs(ytList[ytList.count() - 2].heading - ytList[1].heading) - M_PI) < glm::PIBy2;

        BoundaryInterface::instance()->set_isOutOfBounds(false);
        youTurnPhase = 10;
        turnTooCloseTrigger = false;
        isTurnCreationTooClose = false;
        ytList2.clear();

        if (!AddABSequenceLines(trk.ABLine)) return false;

        return true;
    }
    }

    //just in case
    return false;
}

bool CYouTurn::KStyleTurnCurve(bool isTurnLeft,
                               const CTrack &trk,
                               const CBoundary &bnd)
{
    double tool_width = SettingsManager::instance()->vehicle_toolWidth();
    double tool_offset = SettingsManager::instance()->vehicle_toolOffset();
    double tool_overlap = SettingsManager::instance()->vehicle_toolOverlap();

    //grab the vehicle widths and offsets
    double turnOffset = (tool_width - tool_overlap) * rowSkipsWidth + (isYouTurnRight ? -tool_offset * 2.0 : tool_offset * 2.0);
    double pointSpacing = youTurnRadius * 0.1;

    isHeadingSameWay = trk.curve.isHeadingSameWay;

    int turnIndex = bnd.IsPointInsideTurnArea(CVehicle::instance()->pivotAxlePos);
    if (makeUTurnCounter < 4 || turnIndex != 0)
    {
        youTurnPhase = 0;
        return true;
    }

    makeUTurnCounter = 0;

    if (!FindCurveTurnPoints(trk.curve.curList,trk.curve,bnd))
    {
        FailCreate(__LINE__);
        return false;
    }

    //save a copy
    inClosestTurnPt = CClose(closestTurnPt);

    ytList.clear();

    int count = isHeadingSameWay ? -1 : 1;
    int curveIndex = inClosestTurnPt.curveIndex + count;

    bool pointOutOfBnd = true;
    int stopIfWayOut = 0;

    double head = 0;

    while (pointOutOfBnd)
    {
        stopIfWayOut++;
        pointOutOfBnd = false;

        //creates half a circle starting at the crossing point
        ytList.clear();
        if (curveIndex >= trk.curve.curList.count() || curveIndex < 0)
        {
            FailCreate(__LINE__);
            return false;
        }
        Vec3 currentPos(trk.curve.curList[curveIndex]);

        curveIndex += count;

        if (!isHeadingSameWay) currentPos.heading += M_PI;
        if (currentPos.heading >= glm::twoPI) currentPos.heading -= glm::twoPI;

        ytList.append(currentPos);

        while (fabs(ytList[0].heading - currentPos.heading) < 2.2)
        {
            //Update the position of the car
            currentPos.easting += pointSpacing * sin(currentPos.heading);
            currentPos.northing += pointSpacing * cos(currentPos.heading);

            //Which way are we turning?
            double turnParameter = isTurnLeft ? -1.0 : 1.0;

            //Update the heading
            currentPos.heading += (pointSpacing / youTurnRadius) * turnParameter;

            //Add the new coordinate to the path
            ytList.append(currentPos);
        }

        for (int i = 0; i < ytList.count(); i++)
        {
            if (bnd.IsPointInsideTurnArea(ytList[i]) != 0)
            {
                pointOutOfBnd = true;
                break;
            }
        }
    }

    //move out
    head = ytList[0].heading;
    double cosHead = cos(head) * 0.1;
    double sinHead = sin(head) * 0.1;
    QVector<Vec3> arr2(ytList);
    ytList.clear();

    //step 2 move the turn inside with steps of 0.1 meter
    int j = 0;
    pointOutOfBnd = false;

    while (!pointOutOfBnd)
    {
        stopIfWayOut++;
        pointOutOfBnd = false;
        CVehicle::instance()->distancePivotToTurnLine = glm::DistanceSquared(arr2[0], CVehicle::instance()->pivotAxlePos);

        for (int i = 0; i < arr2.count(); i++)
        {
            arr2[i].easting += (sinHead);
            arr2[i].northing += (cosHead);
        }

        for (j = 0; j < arr2.count(); j++)
        {
            int bob = bnd.IsPointInsideTurnArea(arr2[j]);
            if (bob != 0)
            {
                pointOutOfBnd = true;
                break;
            }
        }

        if (stopIfWayOut == 300 || (CVehicle::instance()->distancePivotToTurnLine < 6))
        {
            //for some reason it doesn't go inside boundary, return empty list
            return false;
        }
    }

    ytList.append(arr2);

    //add start extension from curve points
    curveIndex -= count;

    //point used to set next guidance line
    kStyleNewLookPos = Vec3(ytList[0]);

    //now we go the other way to turn round
    head = ytList[0].heading;
    head -= M_PI;
    if (head < -M_PI) head += glm::twoPI;
    if (head > M_PI) head -= glm::twoPI;

    if (isTurnLeft)
    {
        kStyleNewLookPos.easting += (cos(-head) * turnOffset);
        kStyleNewLookPos.northing += (sin(-head) * turnOffset);
    }
    else
    {
        kStyleNewLookPos.easting -= (cos(-head) * turnOffset);
        kStyleNewLookPos.northing -= (sin(-head) * turnOffset);
    }

    if (head >= glm::twoPI) head -= glm::twoPI;
    else if (head < 0) head += glm::twoPI;

    kStyleNewLookPos.heading = head;

    //add the tail to first turn
    head = ytList[ytList.count() - 1].heading;

    Vec3 pt;
    for (int i = 1; i <= (int)(3 * turnOffset); i++)
    {
        pt.easting = ytList[ytList.count() - 1].easting + (sin(head) * 0.5);
        pt.northing = ytList[ytList.count() - 1].northing + (cos(head) * 0.5);
        pt.heading = 0;
        ytList.append(pt);
    }

    //leading in line of turn
    for (int i = 0; i < 4; i++)
    {
        ytList.insert(0, Vec3(trk.curve.curList[curveIndex + i * count]));
    }

    //fill in the gaps
    double distance;

    int cnt = ytList.count();
    for (int i = 1; i < cnt - 2; i++)
    {
        j = i + 1;
        if (j == cnt - 1) continue;
        distance = glm::DistanceSquared(ytList[i], ytList[j]);
        if (distance > 1)
        {
            Vec3 pointB((ytList[i].easting + ytList[j].easting) / 2.0,
                (ytList[i].northing + ytList[j].northing) / 2.0, ytList[i].heading);

            ytList.insert(j, pointB);
            cnt = ytList.count();
            i--;
        }
    }

    //calculate line headings
    QVector<Vec3> arr(ytList);
    ytList.clear();

    for (int i = 0; i < arr.count() - 1; i++)
    {
        arr[i].heading = atan2(arr[i + 1].easting - arr[i].easting, arr[i + 1].northing - arr[i].northing);
        if (arr[i].heading < 0) arr[i].heading += glm::twoPI;
        ytList.append(arr[i]);
    }

    CVehicle::instance()->distancePivotToTurnLine = glm::Distance(ytList[0], CVehicle::instance()->pivotAxlePos);

    BoundaryInterface::instance()->set_isOutOfBounds(false);
    youTurnPhase = 10;
    turnTooCloseTrigger = false;
    isTurnCreationTooClose = false;

    return true;
}

bool CYouTurn::KStyleTurnAB(bool isTurnLeft,
                            const CABLine &ABLine,
                            const CBoundary &bnd)
{
    double tool_width = SettingsManager::instance()->vehicle_toolWidth();
    double tool_offset = SettingsManager::instance()->vehicle_toolOffset();
    double tool_overlap = SettingsManager::instance()->vehicle_toolOverlap();

    double pointSpacing = youTurnRadius * 0.1;

    int turnIndex = bnd.IsPointInsideTurnArea(CVehicle::instance()->pivotAxlePos);
    if (makeUTurnCounter < 4 || turnIndex != 0)
    {
        youTurnPhase = 0;
        return true;
    }

    makeUTurnCounter = 0;

    //step 1 turn in to the turnline
    if (youTurnPhase == 0)
    {
        BoundaryInterface::instance()->set_isOutOfBounds(true);


        //timer.Start();
        //grab the pure pursuit point right on ABLine
        Vec3 onPurePoint(ABLine.rEastAB, ABLine.rNorthAB, 0);

        //how far are we from any turn boundary
        FindClosestTurnPoint(onPurePoint,ABLine,bnd);

        //save a copy for first point
        inClosestTurnPt = closestTurnPt;

        //already no turnline
        if (inClosestTurnPt.turnLineIndex == -1) return false;

        //calculate the distance to the turnline
        CVehicle::instance()->distancePivotToTurnLine = glm::Distance(CVehicle::instance()->pivotAxlePos, closestTurnPt.closePt);

        //point on AB line closest to pivot axle point from ABLine PurePursuit aka where we are
        rEastYT = ABLine.rEastAB;
        rNorthYT = ABLine.rNorthAB;
        isHeadingSameWay = ABLine.isHeadingSameWay;
        double head = ABLine.abHeading;

        if (!isHeadingSameWay) head += M_PI;
        if (head >= glm::twoPI) head -= glm::twoPI;

        //thistance to turnline from where we are
        double turnDiagDistance = CVehicle::instance()->distancePivotToTurnLine;

        //moves the point to the crossing with the turnline
        rEastYT += (sin(head) * turnDiagDistance);
        rNorthYT += (cos(head) * turnDiagDistance);

        //creates half a circle starting at the crossing point
        ytList.clear();
        Vec3 currentPos(rEastYT, rNorthYT, head);
        ytList.append(currentPos);

        //make semi circle - not quite
        while (fabs(head - currentPos.heading) < 2.2)
        {
            //Update the position of the car
            currentPos.easting += pointSpacing * sin(currentPos.heading);
            currentPos.northing += pointSpacing * cos(currentPos.heading);

            //Which way are we turning?
            double turnParameter = 1.0;

            if (isTurnLeft) turnParameter = -1.0;

            //Update the heading
            currentPos.heading += (pointSpacing / youTurnRadius) * turnParameter;

            //Add the new coordinate to the path
            ytList.append(currentPos);
        }

        //move the half circle to tangent the turnline
        ytList = MoveABTurnInsideTurnLine(ytList, head, bnd);

        //if it couldn't be done this will trigger
        if (ytList.count() < 5 || semiCircleIndex == -1)
        {
            FailCreate(__LINE__);
            return false;
        }

        //point used to set next guidance line
        kStyleNewLookPos = ytList[0];


        //grab the vehicle widths and offsets
        double turnOffset = (tool_width - tool_overlap) * rowSkipsWidth + (isYouTurnRight ? -tool_offset : tool_offset);

        //now we go the other way to turn round
        head = ytList[0].heading;
        head -= M_PI;
        if (head < -M_PI) head += glm::twoPI;
        if (head > M_PI) head -= glm::twoPI;

        if (isTurnLeft)
        {
            kStyleNewLookPos.easting += (cos(-head) * turnOffset);
            kStyleNewLookPos.northing += (sin(-head) * turnOffset);
        }
        else
        {
            kStyleNewLookPos.easting -= (cos(-head) * turnOffset);
            kStyleNewLookPos.northing -= (sin(-head) * turnOffset);
        }

        if (head >= glm::twoPI) head -= glm::twoPI;
        else if (head < 0) head += glm::twoPI;

        kStyleNewLookPos.heading = head;

        //add the tail to first turn
        int count = ytList.count();
        head = ytList[count - 1].heading;

        Vec3 pt;
        for (int i = 1; i <= (int)(3 * turnOffset); i++)
        {
            pt.easting = ytList[count - 1].easting + (sin(head) * i * 0.5);
            pt.northing = ytList[count - 1].northing + (cos(head) * i * 0.5);
            pt.heading = 0;
            ytList.append(pt);
        }

        //leading in line of turn
        head = ABLine.abHeading;
        if (isHeadingSameWay) head += M_PI;
        if (head >= glm::twoPI) head -= glm::twoPI;

        for (int a = 0; a < 8; a++)
        {
            pt.easting = ytList[0].easting + (sin(head) * 0.511);
            pt.northing = ytList[0].northing + (cos(head) * 0.511);
            pt.heading = ytList[0].heading;
            ytList.insert(0, pt);
        }

        //calculate line headings
        QVector<Vec3> arr = ytList;
        ytList.clear();

        //headings of line one
        for (int i = 0; i < arr.count() - 1; i++)
        {
            arr[i].heading = atan2(arr[i + 1].easting - arr[i].easting, arr[i + 1].northing - arr[i].northing);
            if (arr[i].heading < 0) arr[i].heading += glm::twoPI;
            ytList.append(arr[i]);
        }

        CVehicle::instance()->distancePivotToTurnLine = glm::Distance(ytList[0], CVehicle::instance()->pivotAxlePos);

        BoundaryInterface::instance()->set_isOutOfBounds(false);
        youTurnPhase = 10;
        turnTooCloseTrigger = false;
        isTurnCreationTooClose = false;
        return true;
    }

    return true;
}

QVector<Vec3> &CYouTurn::MoveABTurnInsideTurnLine(QVector<Vec3> &uTurnList,
                                                  double head,
                                                  const CBoundary &bnd)
{
    //step 1 make array out of the list so that we can modify the position
    double cosHead = cos(head);
    double sinHead = sin(head);

    int cnt = uTurnList.count();
    QVector<Vec3> arr2 = uTurnList;
    uTurnList.clear();

    semiCircleIndex = -1;
    //step 2 move the turn inside with steps of 1 meter
    bool pointOutOfBnd = BoundaryInterface::instance()->isOutOfBounds();
    int j = 0;
    int stopIfWayOut = 0;
    while (pointOutOfBnd)
    {
        stopIfWayOut++;
        pointOutOfBnd = false;
        CVehicle::instance()->distancePivotToTurnLine = glm::Distance(arr2[0], CVehicle::instance()->pivotAxlePos);

        for (int i = 0; i < cnt; i++)
        {
            arr2[i].easting -= (sinHead);
            arr2[i].northing -= (cosHead);
        }

        for (; j < cnt; j += 1)
        {
            if (bnd.IsPointInsideTurnArea(arr2[j]) != 0)
            {
                pointOutOfBnd = true;
                if (j > 0) j--;
                break;
            }
        }

        if (stopIfWayOut == 1000 || (CVehicle::instance()->distancePivotToTurnLine < 3))
        {
            //for some reason it doesn't go inside boundary, return empty list
            return uTurnList;
        }
    }

    //step 5, we ar now inside turnfence by 0-0.1 meters, move the turn forward until it hits the turnfence in steps of 0.05 meters
    while (!pointOutOfBnd)
    {

        for (int i = 0; i < cnt; i++)
        {
            arr2[i].easting += (sinHead * 0.1);
            arr2[i].northing += (cosHead * 0.1);
        }

        for (int a = 0; a < cnt; a++)
        {
            if (bnd.IsPointInsideTurnArea(arr2[a]) != 0)
            {
                semiCircleIndex = a;
                uTurnList.append(arr2);
                return uTurnList;
            }
        }
    }

    //if empty - no creation.
    return uTurnList;
}

void CYouTurn::FindClosestTurnPoint(Vec3 fromPt,
                                    const CABLine &ABLine,
                                    const CBoundary &bnd)
{
    double eP = fromPt.easting;
    double nP = fromPt.northing;
    double eAB, nAB;
    turnClosestList.clear();

    CClose cClose;

    if (ABLine.isHeadingSameWay)
    {
        eAB = ABLine.currentLinePtB.easting;
        nAB = ABLine.currentLinePtB.northing;
    }
    else
    {
        eAB = ABLine.currentLinePtA.easting;
        nAB = ABLine.currentLinePtA.northing;
    }

    turnClosestList.clear();

    for (int j = 0; j < bnd.bndList.count(); j++)
    {
        for (int i = 0; i < bnd.bndList[j].turnLine.count() - 1; i++)
        {
            int res = GetLineIntersection(
                bnd.bndList[j].turnLine[i].easting,
                bnd.bndList[j].turnLine[i].northing,
                bnd.bndList[j].turnLine[i + 1].easting,
                bnd.bndList[j].turnLine[i + 1].northing,
                eP, nP, eAB, nAB, iE, iN
            );

            if (res == 1)
            {
                cClose = CClose();
                cClose.closePt.easting = iE;
                cClose.closePt.northing = iN;

                double hed = atan2(bnd.bndList[j].turnLine[i + 1].easting - bnd.bndList[j].turnLine[i].easting,
                    bnd.bndList[j].turnLine[i + 1].northing - bnd.bndList[j].turnLine[i].northing);
                if (hed < 0) hed += glm::twoPI;
                cClose.closePt.heading = hed;
                cClose.turnLineNum = j;
                cClose.turnLineIndex = i;

                turnClosestList.append(cClose);
            }
        }
    }

    //determine closest point
    double minDistance = glm::DOUBLE_MAX;

    if (turnClosestList.count() > 0)
    {
        for (int i = 0; i < turnClosestList.count(); i++)
        {
            double dist = (((fromPt.easting - turnClosestList[i].closePt.easting) * (fromPt.easting - turnClosestList[i].closePt.easting))
                            + ((fromPt.northing - turnClosestList[i].closePt.northing) * (fromPt.northing - turnClosestList[i].closePt.northing)));

            if (minDistance >= dist)
            {

                minDistance = dist;
                closestTurnPt = turnClosestList[i];
            }
        }
    }
}

//needs CABCurve, CBoundary, called from CYouTurn::buildCurvePatternYouTurn
bool CYouTurn::FindCurveTurnPoints(const QVector<Vec3> &xList,
                                   const CABCurve &curve,
                                   const CBoundary &bnd
                                   )
{
    //find closet AB Curve point that will cross and go out of bounds
    int Count = curve.isHeadingSameWay ? 1 : -1;
    int turnNum = 99;
    int j;

    closestTurnPt = CClose();

    for (j = curve.currentLocationIndex; j > 0 && j < xList.count(); j += Count)
    {
        int turnIndex = bnd.IsPointInsideTurnArea(xList[j]);
        if (turnIndex != 0)
        {
            closestTurnPt.curveIndex = j - Count;
            closestTurnPt.turnLineNum = turnIndex;
            turnNum = turnIndex;
            break;
        }
    }

    if (turnNum < 0) //uturn will be on outer boundary turn
    {
        closestTurnPt.turnLineNum = 0;
        turnNum = 0;
    }
    else if (turnNum == 99)
    {
        //curve does not cross a boundary - oops
        isTurnCreationNotCrossingError = true;
        return false;
    }

    if (closestTurnPt.curveIndex == -1)
    {
        isTurnCreationNotCrossingError = true;
        return false;
    }


    for (int i = 0; i < bnd.bndList[turnNum].turnLine.count() - 1; i++)
    {
        int res = GetLineIntersection(
                bnd.bndList[turnNum].turnLine[i].easting,
                bnd.bndList[turnNum].turnLine[i].northing,
                bnd.bndList[turnNum].turnLine[i + 1].easting,
                bnd.bndList[turnNum].turnLine[i + 1].northing,

                xList[closestTurnPt.curveIndex].easting,
                xList[closestTurnPt.curveIndex].northing,
                xList[closestTurnPt.curveIndex + Count].easting,
                xList[closestTurnPt.curveIndex + Count].northing,

                iE, iN);

        if (res == 1)
        {
            closestTurnPt.closePt.easting = iE;
            closestTurnPt.closePt.northing = iN;

            double hed = atan2(bnd.bndList[turnNum].turnLine[i + 1].easting - bnd.bndList[turnNum].turnLine[i].easting,
                bnd.bndList[turnNum].turnLine[i + 1].northing - bnd.bndList[turnNum].turnLine[i].northing);
            if (hed < 0) hed += glm::twoPI;
            crossingheading = hed;
            closestTurnPt.closePt.heading = hed;
            closestTurnPt.turnLineIndex = i;

            break;
        }
    }

    return closestTurnPt.turnLineIndex != -1 && closestTurnPt.curveIndex != -1;
    //return true;


}

bool CYouTurn::FindCurveOutTurnPoint(CABCurve &thisCurve,
                                     CABCurve &nextCurve,
                                     CClose inPt,
                                     bool isTurnLineSameWay,
                                     const CBoundary &bnd
                                     )
{
    int a = isTurnLineSameWay ? 1 : -1;

    int turnLineIndex = inPt.turnLineIndex;
    int turnLineNum = inPt.turnLineNum;
    int stopTurnLineIndex = inPt.turnLineIndex - a;
    if (stopTurnLineIndex < 0) stopTurnLineIndex = bnd.bndList[turnLineNum].turnLine.count() - 3;
    if (stopTurnLineIndex > bnd.bndList[turnLineNum].turnLine.count() - 1) turnLineIndex = 3;


    int loopCount = 0;
    for (; turnLineIndex != stopTurnLineIndex; turnLineIndex += a)
    {
        loopCount++;
        if (turnLineIndex < 0) turnLineIndex = bnd.bndList[turnLineNum].turnLine.count() - 2;
        if (turnLineIndex > bnd.bndList[turnLineNum].turnLine.count() - 2) turnLineIndex = 0;

        if (loopCount <= 5)
        {
            Vec3 tlStart = bnd.bndList[turnLineNum].turnLine[turnLineIndex];
            Vec3 tlEnd = bnd.bndList[turnLineNum].turnLine[turnLineIndex + 1];

            if (nextCurve.curList.count() > 0) {
                if (nextCurve.curList.count() > 1)
                    qCDebug(cyouturn_log) << "FindCurveOutTurnPoint: nextCurve[last]:" << nextCurve.curList[nextCurve.curList.count()-1].easting << nextCurve.curList[nextCurve.curList.count()-1].northing;
            }
        }

        for (int i = 0; i < nextCurve.curList.count() - 2; i++)
        {
            int res = GetLineIntersection(
                            bnd.bndList[turnLineNum].turnLine[turnLineIndex].easting,
                            bnd.bndList[turnLineNum].turnLine[turnLineIndex].northing,
                            bnd.bndList[turnLineNum].turnLine[turnLineIndex + 1].easting,
                            bnd.bndList[turnLineNum].turnLine[turnLineIndex + 1].northing,

                            nextCurve.curList[i].easting,
                            nextCurve.curList[i].northing,
                            nextCurve.curList[i + 1].easting,
                            nextCurve.curList[i + 1].northing,
                            iE, iN);
            if (res == 1)
            {
                closestTurnPt = CClose();
                closestTurnPt.closePt.easting = iE;
                closestTurnPt.closePt.northing = iN;
                closestTurnPt.closePt.heading = nextCurve.curList[i].heading;
                closestTurnPt.turnLineIndex = turnLineIndex;
                closestTurnPt.curveIndex = i;
                closestTurnPt.turnLineHeading = bnd.bndList[turnLineNum].turnLine[turnLineIndex].heading;
                closestTurnPt.turnLineNum = turnLineNum;
                return true;
            }
        }

        for (int i = 0; i < thisCurve.curList.count() - 2; i++)
        {
            int res = GetLineIntersection(
                            bnd.bndList[turnLineNum].turnLine[turnLineIndex].easting,
                            bnd.bndList[turnLineNum].turnLine[turnLineIndex].northing,
                            bnd.bndList[turnLineNum].turnLine[turnLineIndex + 1].easting,
                            bnd.bndList[turnLineNum].turnLine[turnLineIndex + 1].northing,

                            thisCurve.curList[i].easting,
                            thisCurve.curList[i].northing,
                            thisCurve.curList[i + 1].easting,
                            thisCurve.curList[i + 1].northing,

                            iE, iN);
            if (res == 1)
            {
                if ((i < inPt.curveIndex && thisCurve.isHeadingSameWay) || (i > inPt.curveIndex && !thisCurve.isHeadingSameWay))
                {
                    return false; //hitting the curve behind us
                }
                else if (i == inPt.curveIndex)
                {
                    //do nothing hitting the curve at the same place as in
                }
                else
                {
                    closestTurnPt = CClose();
                    closestTurnPt.closePt.easting = iE;
                    closestTurnPt.closePt.northing = iN;
                    closestTurnPt.closePt.heading = thisCurve.curList[i].heading;
                    closestTurnPt.turnLineIndex = turnLineIndex;
                    closestTurnPt.curveIndex = i;
                    closestTurnPt.turnLineHeading = bnd.bndList[turnLineNum].turnLine[turnLineIndex].heading;
                    closestTurnPt.turnLineNum = turnLineNum;
                    isOutSameCurve = true;
                    nextCurve = thisCurve;
                    return true;
                }
            }
        }
    }
    return false;
}

bool CYouTurn::FindABOutTurnPoint(CABLine &thisCurve,
                                  CABLine &nextCurve,
                                  CClose inPt, bool isTurnLineSameWay,
                                  const CABLine &ABLine,
                                  const CBoundary &bnd
                                  )
{
    int a = isTurnLineSameWay ? 1 : -1;

    int turnLineIndex = inPt.turnLineIndex;
    int turnLineNum = inPt.turnLineNum;
    int stopTurnLineIndex = inPt.turnLineIndex - a;
    if (stopTurnLineIndex < 0) stopTurnLineIndex = bnd.bndList[turnLineNum].turnLine.count() - 3;
    if (stopTurnLineIndex > bnd.bndList[turnLineNum].turnLine.count() - 1) turnLineIndex = 3;


    for (; turnLineIndex != stopTurnLineIndex; turnLineIndex += a)
    {
        if (turnLineIndex < 0) turnLineIndex = bnd.bndList[turnLineNum].turnLine.count() - 2;
        if (turnLineIndex > bnd.bndList[turnLineNum].turnLine.count() - 2) turnLineIndex = 0;


        int res = GetLineIntersection(
                        bnd.bndList[turnLineNum].turnLine[turnLineIndex].easting,
                        bnd.bndList[turnLineNum].turnLine[turnLineIndex].northing,
                        bnd.bndList[turnLineNum].turnLine[turnLineIndex + 1].easting,
                        bnd.bndList[turnLineNum].turnLine[turnLineIndex + 1].northing,

                        nextCurve.currentLinePtA.easting,
                        nextCurve.currentLinePtA.northing,
                        nextCurve.currentLinePtB.easting,
                        nextCurve.currentLinePtB.northing,
                        iE, iN);
        if (res == 1)
        {
            closestTurnPt = CClose();
            closestTurnPt.closePt.easting = iE;
            closestTurnPt.closePt.northing = iN;
            closestTurnPt.closePt.heading = nextCurve.abHeading;
            closestTurnPt.turnLineIndex = turnLineIndex;
            closestTurnPt.curveIndex = -1;
            closestTurnPt.turnLineHeading = bnd.bndList[turnLineNum].turnLine[turnLineIndex].heading;
            closestTurnPt.turnLineNum = turnLineNum;
            return true;
        }



        int res2 = GetLineIntersection(
                        bnd.bndList[turnLineNum].turnLine[turnLineIndex].easting,
                        bnd.bndList[turnLineNum].turnLine[turnLineIndex].northing,
                        bnd.bndList[turnLineNum].turnLine[turnLineIndex + 1].easting,
                        bnd.bndList[turnLineNum].turnLine[turnLineIndex + 1].northing,

                        thisCurve.currentLinePtA.easting,
                        thisCurve.currentLinePtA.northing,
                        thisCurve.currentLinePtB.easting,
                        thisCurve.currentLinePtB.northing,

                        iE, iN);
        if (res2 == 1)
        {
            double hed;
            //TODO: I think this ABLine can be replaced with just thisCurve
            if (ABLine.isHeadingSameWay) hed = atan2(ABLine.rEastAB - iE, ABLine.rNorthAB - iN);
            else hed = atan2(iE - ABLine.rEastAB, iN - ABLine.rNorthAB);
            if (hed < 0) hed += glm::twoPI;
            //hed = Math.Round(hed, 3);
            //double hedAB = Math.Round(thisCurve.abHeading, 3);

            if (fabs(hed - thisCurve.abHeading) < 0.0001)
            {
                return false; //hitting the curve behind us
            }
            else if (turnLineIndex == inPt.turnLineIndex)
            {
                //do nothing hitting the curve at the same place as in
            }
            else
            {
                closestTurnPt = CClose();
                closestTurnPt.closePt.easting = iE;
                closestTurnPt.closePt.northing = iN;
                closestTurnPt.closePt.heading = thisCurve.abHeading;
                closestTurnPt.turnLineIndex = turnLineIndex;
                closestTurnPt.curveIndex = -1;
                closestTurnPt.turnLineHeading = bnd.bndList[turnLineNum].turnLine[turnLineIndex].heading;
                closestTurnPt.turnLineNum = turnLineNum;
                isOutSameCurve = true;
                nextCurve = thisCurve;
                return true;
            }
        }
    }
    return false;

}

bool CYouTurn::FindInnerTurnPoints(Vec3 fromPt,
                                   double inDirection,
                                   CClose refClosePt,
                                   bool isTurnLineSameWay,
                                   const CBoundary &bnd
                                   )
{
    double eP, nP;

    eP = fromPt.easting + sin(inDirection);
    nP = fromPt.northing + cos(inDirection);

    int a = isTurnLineSameWay ? 1 : -1;

    int turnLineIndex = refClosePt.turnLineIndex;
    int turnLineNum = refClosePt.turnLineNum;
    int stopTurnLineIndex = refClosePt.turnLineIndex - a;
    if (stopTurnLineIndex < 0) stopTurnLineIndex = bnd.bndList[turnLineNum].turnLine.count() - 3;
    if (stopTurnLineIndex > bnd.bndList[turnLineNum].turnLine.count() - 1) turnLineIndex = 3;


    for (; turnLineIndex != stopTurnLineIndex; turnLineIndex += a)
    {
        if (turnLineIndex < 0) turnLineIndex = bnd.bndList[turnLineNum].turnLine.count() - 2;
        if (turnLineIndex > bnd.bndList[turnLineNum].turnLine.count() - 2) turnLineIndex = 0;


        int res = GetLineIntersection(
            bnd.bndList[turnLineNum].turnLine[turnLineIndex].easting,
            bnd.bndList[turnLineNum].turnLine[turnLineIndex].northing,
            bnd.bndList[turnLineNum].turnLine[turnLineIndex + 1].easting,
            bnd.bndList[turnLineNum].turnLine[turnLineIndex + 1].northing,

            fromPt.easting,
            fromPt.northing, eP, nP, iE, iN);
        if (res == 1)
        {
            closestTurnPt = CClose();
            closestTurnPt.closePt.easting = iE;
            closestTurnPt.closePt.northing = iN;
            closestTurnPt.closePt.heading = -1; //isnt needed but could be calculated
            closestTurnPt.turnLineIndex = turnLineIndex;
            closestTurnPt.curveIndex = -1;
            closestTurnPt.turnLineHeading = bnd.bndList[turnLineNum].turnLine[turnLineIndex].heading;
            closestTurnPt.turnLineNum = turnLineNum;
            return true;
        }

    }
    return false;
}

bool CYouTurn::FindCurveTurnPoint(const CABCurve &thisCurve,
                                  const CBoundary &bnd
                                  )
{
    //AAA Is updated but not tested....
    //find closet AB Curve point that will cross and go out of bounds
    //NOTE: as of v6.3.3 thisCurve is also the same as mf.curve so
    //I use it in the line below instead of mf.curve

    int Count = thisCurve.isHeadingSameWay ? 1 : -1;
    int turnNum = 99;
    int j;

    closestTurnPt = CClose();

    for (j = thisCurve.currentLocationIndex; j > 0 && j < thisCurve.curList.count(); j += Count)
    {
        int turnIndex = bnd.IsPointInsideTurnArea(thisCurve.curList[j]);
        if (turnIndex != 0)
        {
            closestTurnPt.curveIndex = j - Count;
            closestTurnPt.turnLineNum = turnIndex;
            turnNum = turnIndex;
            break;
        }
    }

    if (turnNum < 0) //uturn will be on outer boundary turn
    {
        closestTurnPt.turnLineNum = 0;
        turnNum = 0;
    }
    else if (turnNum == 99)
    {
        //curve does not cross a boundary - oops
        isTurnCreationNotCrossingError = true;
        return false;
    }

    if (closestTurnPt.curveIndex == -1)
    {
        isTurnCreationNotCrossingError = true;
        return false;
    }


    for (int i = 0; i < bnd.bndList[turnNum].turnLine.count() - 1; i++)
    {
        int res = GetLineIntersection(
                bnd.bndList[turnNum].turnLine[i].easting,
                bnd.bndList[turnNum].turnLine[i].northing,
                bnd.bndList[turnNum].turnLine[i + 1].easting,
                bnd.bndList[turnNum].turnLine[i + 1].northing,

                thisCurve.curList[closestTurnPt.curveIndex].easting,
                thisCurve.curList[closestTurnPt.curveIndex].northing,
                thisCurve.curList[closestTurnPt.curveIndex + Count].easting,
                thisCurve.curList[closestTurnPt.curveIndex + Count].northing,

                iE, iN);

        if (res == 1)
        {
            closestTurnPt.closePt.easting = iE;
            closestTurnPt.closePt.northing = iN;

            /*double hed = Math.Atan2(mf.bnd.bndList[turnNum].turnLine[i + 1].easting - mf.bnd.bndList[turnNum].turnLine[i].easting,
                mf.bnd.bndList[turnNum].turnLine[i + 1].northing - mf.bnd.bndList[turnNum].turnLine[i].northing);
            if (hed < 0) hed += glm.twoPI;
            crossingheading = hed;*/
            closestTurnPt.closePt.heading = thisCurve.curList[closestTurnPt.curveIndex].heading;
            closestTurnPt.turnLineIndex = i;
            closestTurnPt.turnLineNum = turnNum;
            closestTurnPt.turnLineHeading = bnd.bndList[turnNum].turnLine[i].heading;
            if (!thisCurve.isHeadingSameWay && closestTurnPt.curveIndex > 0) closestTurnPt.curveIndex--;

            break;
        }
    }

    bool result = closestTurnPt.turnLineIndex != -1 && closestTurnPt.curveIndex != -1;
    return result;
}

void CYouTurn::FindABTurnPoint(Vec3 fromPt,
                               const CABLine &ABLine,
                               const CBoundary &bnd
                               )
{
    double eP = fromPt.easting;
    double nP = fromPt.northing;
    double eAB, nAB;
    turnClosestList.clear();

    CClose cClose;

    if (ABLine.isHeadingSameWay)
    {
        eAB = ABLine.currentLinePtB.easting;
        nAB = ABLine.currentLinePtB.northing;
    }
    else
    {
        eAB = ABLine.currentLinePtA.easting;
        nAB = ABLine.currentLinePtA.northing;
    }

    turnClosestList.clear();

    for (int j = 0; j < bnd.bndList.count(); j++)
    {
        for (int i = 0; i < bnd.bndList[j].turnLine.count() - 1; i++)
        {
            int res = GetLineIntersection(
                bnd.bndList[j].turnLine[i].easting,
                bnd.bndList[j].turnLine[i].northing,
                bnd.bndList[j].turnLine[i + 1].easting,
                bnd.bndList[j].turnLine[i + 1].northing,
                eP, nP, eAB, nAB, iE, iN
            );

            if (res == 1)
            {
                cClose = CClose();
                cClose.closePt.easting = iE;
                cClose.closePt.northing = iN;

                double hed = atan2(bnd.bndList[j].turnLine[i + 1].easting - bnd.bndList[j].turnLine[i].easting,
                    bnd.bndList[j].turnLine[i + 1].northing - bnd.bndList[j].turnLine[i].northing);
                if (hed < 0) hed += glm::twoPI;
                cClose.closePt.heading = hed;
                cClose.turnLineHeading = bnd.bndList[j].turnLine[i].heading;
                cClose.turnLineNum = j;
                cClose.turnLineIndex = i;

                turnClosestList.append(cClose);
            }
        }
    }

    //determine closest point
    double minDistance = glm::DOUBLE_MAX;

    if (turnClosestList.count() > 0)
    {
        for (int i = 0; i < turnClosestList.count(); i++)
        {
            double dist = (((fromPt.easting - turnClosestList[i].closePt.easting) * (fromPt.easting - turnClosestList[i].closePt.easting))
                            + ((fromPt.northing - turnClosestList[i].closePt.northing) * (fromPt.northing - turnClosestList[i].closePt.northing)));

            if (minDistance >= dist)
            {

                minDistance = dist;
                closestTurnPt = turnClosestList[i];
            }
        }
    }
}

bool CYouTurn::AddABSequenceLines(const CABLine &ABLine)
{
    double inhead = ABLine.abHeading;
    if (!ABLine.isHeadingSameWay) inhead += M_PI;
    if (inhead > glm::twoPI) inhead -= glm::twoPI;

    double outhead = inhead;
    if (isOutSameCurve) outhead += M_PI;
    if (outhead > glm::twoPI) outhead -= glm::twoPI;

    //how many points straight out (match original C# - use youTurnStartOffset setting)
    double lenny = youTurnStartOffset * 2.0;

    Vec3 pt;
    for (int a = 0; a < lenny; a++)
    {
        pt.easting = ytList[0].easting - (sin(inhead) * pointSpacing);
        pt.northing = ytList[0].northing - (cos(inhead) * pointSpacing);
        pt.heading = inhead;
        ytList.insert(0, pt);
    }

    int count = ytList.count();

    for (int i = 0; i <= lenny; i++)
    {
        pt.easting = ytList[count - 1].easting - (sin(outhead) * i * pointSpacing);
        pt.northing = ytList[count - 1].northing - (cos(outhead) * i * pointSpacing);
        pt.heading = outhead;
        ytList.append(pt);
    }

    double distancePivotToTurnLine;
    count = ytList.count();
    for (int i = 0; i < count; i += 2)
    {
        distancePivotToTurnLine = glm::DistanceSquared(ytList[i], CVehicle::instance()->pivotAxlePos);
        if (distancePivotToTurnLine > 3)
        {
            isTurnCreationTooClose = false;
        }
        else
        {
            //set the flag to Critical stop machine
            FailCreate(__LINE__);
            return false;
        }
    }

    return true;

}

bool CYouTurn::AddCurveSequenceLines(const CABCurve &curve,
                                     const CABCurve &nextCurve
                                     )
{
    //how many points striaght out (match original C# - use youTurnStartOffset setting)
    double lenny = youTurnStartOffset * 2.0;
    bool sameWay = curve.isHeadingSameWay;
    int a = sameWay ? -1 : 1;

    for (int i = 0; i < lenny && i > -lenny; i += a)
    {
        ytList.insert(0, Vec3(curve.curList[inClosestTurnPt.curveIndex]));
        inClosestTurnPt.curveIndex += a;
        if (inClosestTurnPt.curveIndex < 2 || inClosestTurnPt.curveIndex > curve.curList.count() - 3)
        {
            FailCreate(__LINE__);
            return false;
        }
    }
    if (isOutSameCurve) sameWay = !sameWay;
    a = sameWay ? -1 : 1;

    for (int i = 0; i < lenny && i > -lenny; i += a)
    {
        if (outClosestTurnPt.curveIndex < 2 || outClosestTurnPt.curveIndex > nextCurve.curList.count() - 3)
        {
            FailCreate(__LINE__);
            return false;
        }
        ytList.append(Vec3(nextCurve.curList[outClosestTurnPt.curveIndex]));
        outClosestTurnPt.curveIndex += a;
    }

    return true;
}

int CYouTurn::GetLineIntersection(double p0x, double p0y, double p1x, double p1y, double p2x, double p2y, double p3x, double p3y, double &iEast, double &iNorth)
{
    double s1x, s1y, s2x, s2y;
    s1x = p1x - p0x;
    s1y = p1y - p0y;

    s2x = p3x - p2x;
    s2y = p3y - p2y;

    double s, t;
    s = (-s1y * (p0x - p2x) + s1x * (p0y - p2y)) / (-s2x * s1y + s1x * s2y);

    if (s >= 0 && s <= 1)
    {
        //check oher side
        t = (s2x * (p0y - p2y) - s2y * (p0x - p2x)) / (-s2x * s1y + s1x * s2y);
        if (t >= 0 && t <= 1)
        {
            // Collision detected
            iEast = p0x + (t * s1x);
            iNorth = p0y + (t * s1y);
            return 1;
        }
    }

    return 0; // No collision
}

QVector<Vec3> CYouTurn::MoveTurnInsideTurnLine(QVector<Vec3> uTurnList,
                                               double head,
                                               bool deleteSecondHalf,
                                               bool invertHeading,
                                               const CBoundary &bnd)
{
    //step 1 make array out of the list so that we can modify the position
    double cosHead = cos(head);
    double sinHead = sin(head);
    int cnt = uTurnList.count();

    QVector<Vec3> arr2(uTurnList);
    uTurnList.clear();

    semiCircleIndex = -1;
    //step 2 move the turn inside with steps of 1 meter
    bool pointOutOfBnd = BoundaryInterface::instance()->isOutOfBounds();
    int j = 0;
    int stopIfWayOut = 0;
    while (pointOutOfBnd)
    {
        stopIfWayOut++;
        pointOutOfBnd = false;
        CVehicle::instance()->distancePivotToTurnLine = glm::Distance(arr2[0], CVehicle::instance()->pivotAxlePos);

        for (int i = 0; i < cnt; i++)
        {
            arr2[i].easting -= (sinHead);
            arr2[i].northing -= (cosHead);
        }

        for (; j < cnt; j += 1)
        {
            if (bnd.IsPointInsideTurnArea(arr2[j]) != 0)
            {
                pointOutOfBnd = true;
                if (j > 0) j--;
                break;
            }
        }

        if (stopIfWayOut == 1000 || (CVehicle::instance()->distancePivotToTurnLine < 3))
        {
            //for some reason it doesn't go inside boundary, return empty list
            return uTurnList;
        }
    }

    //step 3, we ar now inside turnline, move the turn forward until it hits the turnfence in steps of 0.1 meters
    while (!pointOutOfBnd)
    {
        for (int i = 0; i < cnt; i++)
        {
            arr2[i].easting += (sinHead * 0.1);
            arr2[i].northing += (cosHead * 0.1);
        }

        for (int a = 0; a < cnt; a++)
        {
            if (bnd.IsPointInsideTurnArea(arr2[a]) != 0)
            {
                semiCircleIndex = a;
                pointOutOfBnd = true;
                break;

            }
        }
    }

    //step 4, Should we delete the points after the one that is outside? and where the points made in the wrong direction?
    for (int i = 0; i < cnt; i++)
    {
        if (i == semiCircleIndex && deleteSecondHalf)
            break;
        if (invertHeading) arr2[i].heading += M_PI;
        if (arr2[i].heading >= glm::twoPI) arr2[i].heading -= glm::twoPI;
        else if (arr2[i].heading < 0) arr2[i].heading += glm::twoPI;
        uTurnList.append(arr2[i]);
    }

    //we have succesfully moved the turn inside
    BoundaryInterface::instance()->set_isOutOfBounds(false);

    //if empty - no creation.
    return uTurnList;

}

void CYouTurn::SmoothYouTurn(int smPts)
{
    //count the reference list of original curve
    int cnt = ytList.count();

    //the temp array
    QVector<Vec3> arr;
    arr.fill(Vec3(0,0,0),cnt); //not quite how AOG does it but should work

    //read the points before and after the setpoint
    for (int s = 0; s < smPts / 2; s++)
    {
            arr[s].easting = ytList[s].easting;
            arr[s].northing = ytList[s].northing;
            arr[s].heading = ytList[s].heading;
    }

    for (int s = cnt - (smPts / 2); s < cnt; s++)
    {
            arr[s].easting = ytList[s].easting;
            arr[s].northing = ytList[s].northing;
            arr[s].heading = ytList[s].heading;
    }

    //average them - center weighted average
    for (int i = smPts / 2; i < cnt - (smPts / 2); i++)
    {
            for (int j = -smPts / 2; j < smPts / 2; j++)
            {
                arr[i].easting += ytList[j + i].easting;
                arr[i].northing += ytList[j + i].northing;
            }
            arr[i].easting /= smPts;
            arr[i].northing /= smPts;
            arr[i].heading = ytList[i].heading;
    }

    ytList.clear();

    //calculate new headings on smoothed line
    for (int i = 1; i < cnt - 1; i++)
    {
            arr[i].heading = atan2(arr[i + 1].easting - arr[i].easting,
                                   arr[i + 1].northing - arr[i].northing);
            if (arr[i].heading < 0) arr[i].heading += glm::twoPI;
            ytList.append(arr[i]);
    }
}

//called to initiate turn
// The turn path starts with an entry leg that is the current pass, so the
// vehicle is on the path as soon as it drives along any part of it. Waiting
// to pass within 1 m of one point (ytList[5]) missed the trigger when the
// vehicle ran more than 1 m off a curve, and the turn started late.
// The heading check keeps the exit leg, which runs the other way, from
// counting. Same rule as AgOpenWeb (IsOnPath, #306).
bool CYouTurn::IsOnTurnPath(const Vec3 &pos) const
{
    const double onPathLateral = 1.5;           // metres
    const double alignmentTolerance = M_PI / 9; // 20 degrees

    double bestD2 = glm::DOUBLE_MAX;
    int best = -1;
    for (int i = 0; i < ytList.count() - 1; i++)
    {
        double ax = ytList[i].easting, ay = ytList[i].northing;
        double dx = ytList[i + 1].easting - ax, dy = ytList[i + 1].northing - ay;
        double len2 = dx * dx + dy * dy;
        if (len2 < 1e-9) continue;
        double t = ((pos.easting - ax) * dx + (pos.northing - ay) * dy) / len2;
        if (t < 0) t = 0; else if (t > 1) t = 1;
        double ex = ax + t * dx - pos.easting, ey = ay + t * dy - pos.northing;
        double d2 = ex * ex + ey * ey;
        if (d2 < bestD2) { bestD2 = d2; best = i; }
    }
    if (best < 0 || bestD2 > onPathLateral * onPathLateral) return false;

    double segHeading = atan2(ytList[best + 1].easting - ytList[best].easting,
                              ytList[best + 1].northing - ytList[best].northing);
    double diff = pos.heading - segHeading;
    while (diff > M_PI) diff -= glm::twoPI;
    while (diff < -M_PI) diff += glm::twoPI;
    return fabs(diff) < alignmentTolerance;
}

void CYouTurn::YouTurnTrigger(CTrack &trk)
{   qDebug()<<"CYouTurn you skip";
    //trigger pulled
    isYouTurnTriggered = true;

    if (!isGoingStraightThrough)
    {
        // isTurnLeft is the inverse of isYouTurnRight
        bool isTurnLeft = !isYouTurnRight;

        trk.curve.howManyPathsAway += (isTurnLeft ^ trk.curve.isHeadingSameWay) ? rowSkipsWidth : -rowSkipsWidth;
        trk.curve.isHeadingSameWay = !trk.curve.isHeadingSameWay;

        trk.ABLine.howManyPathsAway += (isTurnLeft ^ trk.ABLine.isHeadingSameWay) ? rowSkipsWidth : -rowSkipsWidth;
        trk.ABLine.isHeadingSameWay = !trk.ABLine.isHeadingSameWay;
    }

    if (isGoingStraightThrough)
        isYouTurnRight = !isYouTurnRight;

    if (alternateSkips == 1 && rowSkipsWidth2 > 1)
    {
            if (--turnSkips == 0)
            {   qDebug()<<"turnSkips" << turnSkips;
                turnSkips = rowSkipsWidth2 * 2 - 1;
                isYouTurnRight = !isYouTurnRight;
            }
            else if ((previousBigSkip = !previousBigSkip))
            { rowSkipsWidth = rowSkipsWidth2 - 1;
                qDebug()<<"previousBigSkip";}
            else
            { rowSkipsWidth = rowSkipsWidth2;
                qDebug()<<"rowSkipsWidth"<< rowSkipsWidth;}
    }

    else if (alternateSkips == 2 && rowSkipsWidth2 > 1)
    {   qDebug()<<"turnSkips" << turnSkips;

        if (--turnSkips == 0) // считаем повороты
        {   // 2

            turnSkips = rowSkipsWidth2;
            rowSkipsWidth = floor(rowSkipsWidth2*1.5);
            qDebug()<<"rowSkipsWidth" << rowSkipsWidth;
            previousBigSkip = !previousBigSkip;
            if (rowSkipsWidth2 % 2 != 0){
            isYouTurnRight = !isYouTurnRight;
            }
        }
        else if (previousBigSkip) {rowSkipsWidth = rowSkipsWidth2-1;
            previousBigSkip = !previousBigSkip;}

        else rowSkipsWidth = rowSkipsWidth - 1;
    }

    else if (alternateSkips == 3 && rowSkipsWidth2 > 1)
    {   qDebug()<<"turnSkips" << turnSkips;

        if (--turnSkips == 0) // считаем повороты
        {   // 2

            turnSkips = rowSkipsWidth2;
            rowSkipsWidth = rowSkipsWidth2-floor(rowSkipsWidth2*0.5);
            qDebug()<<"rowSkipsWidth" << rowSkipsWidth;
            previousBigSkip = !previousBigSkip;
            isYouTurnRight = !isYouTurnRight;
            if (rowSkipsWidth2 % 2 == 0){
                rowSkipsWidth = rowSkipsWidth2-floor(rowSkipsWidth2*0.5) + 1;
                if (!previousBigSkip) isYouTurnRight = !isYouTurnRight;
            }

        }
        else if (previousBigSkip) {rowSkipsWidth = 1;
            previousBigSkip = !previousBigSkip;}

        else rowSkipsWidth = rowSkipsWidth+1;
    }

    else isYouTurnRight = !isYouTurnRight;

    if (uTurnStyle == 1)
    {
            pt3Phase = 0;
    }
}

//Normal copmpletion of youturn
void CYouTurn::CompleteYouTurn()
{
    qCDebug(cyouturn_log) << "CompleteYouTurn, progress" << maxProgressIndexReached << "of" << ytList.count();
    isYouTurnTriggered = false;
    ResetCreatedYouTurn();
    //mf.sounds.isBoundAlarming = false;
    emit turnOffBoundAlarm();
}

void CYouTurn::Set_Alternate_skips()
{
    rowSkipsWidth2 = rowSkipsWidth;
    turnSkips = rowSkipsWidth2 * 2 - 1;
    previousBigSkip = false;
    if (alternateSkips == 2){ turnSkips = rowSkipsWidth2;}
    if (alternateSkips == 3){ turnSkips = rowSkipsWidth2; rowSkipsWidth = 1;}
}


//something went seriously wrong so reset everything
void CYouTurn::ResetYouTurn()
{
    //fix you turn
    isYouTurnTriggered = false;
    makeUTurnCounter = 0;
    ytList.clear();
    ResetCreatedYouTurn();
    emit turnOffBoundAlarm();
    isTurnCreationTooClose = false;
    isTurnCreationNotCrossingError = false;
    emit uTurnReset(); //receiver will cancel pgn 239.uturn byte
}

void CYouTurn::ResetCreatedYouTurn()
{
    youTurnPhase = 0;
    ytList.clear();
    pt3Phase = 0;
    makeUTurnCounter = 0;
    emit uTurnReset(); //ask receiver to cancel pgn 239 uturn byte
    isOutSameCurve = false;
    isGoingStraightThrough = false;
    maxProgressIndexReached = 0;
}

void CYouTurn::swapAutoYouTurnDirection() {
     if (!isYouTurnTriggered)
     {
         isYouTurnRight = !isYouTurnRight;
         ResetCreatedYouTurn();
     }
}

 void CYouTurn::manualUTurn(bool right)
{
    BACKEND_TRACK(track);

    if (isYouTurnTriggered) {
        ResetYouTurn();
    }else {
        loadSettings();
        BuildManualYouTurn(right, true, track);
   }
}

void CYouTurn::lateral(bool right)
{
    BACKEND_TRACK(track);

    BuildManualYouLateral(!right, track);
}

void CYouTurn::toggleAutoYouTurn() {

    QDEBUG<<"activate youturn";

    loadSettings();
    isTurnCreationTooClose = false;


    if (!MainWindowState::instance()->isYouTurnBtnOn())
    {
        //new direction so reset where to put turn diagnostic
        ResetCreatedYouTurn();

        if (!MainWindowState::instance()->isBtnAutoSteerOn()) return;
        MainWindowState::instance()->set_isYouTurnBtnOn(true);
        isTurnCreationTooClose = false;
        isTurnCreationNotCrossingError = false;
        ResetYouTurn();
     }
     else
     {
        MainWindowState::instance()->set_isYouTurnBtnOn(false);
        ResetYouTurn();

        //new direction so reset where to put turn diagnostic
        ResetCreatedYouTurn();

     }
}

void CYouTurn::toggleYouSkip() {
    QDEBUG << "Toggle youturn skip";

    alternateSkips = alternateSkips+1;
    if (alternateSkips > 3) alternateSkips = 0;

    QDEBUG<<"you skip clicked"<<alternateSkips;

    if (alternateSkips > 0)
    {
        //btnYouSkipEnable.Image = Resources.YouSkipOn;
        //make sure at least 1
        if (rowSkipsWidth < 2)
        {
            rowSkipsWidth = 2;
            //cboxpRowWidth.Text = "1";
        }
        Set_Alternate_skips();
        ResetCreatedYouTurn();

        //if (!MainWindowState::instance()->isYouTurnBtnOn()) btnAutoYouTurn.PerformClick();
    }
}

void CYouTurn::FailCreate(int line)
{
    qCDebug(cyouturn_log) << "FailCreate from cyouturn.cpp line" << line << "phase" << youTurnPhase
                          << "pivot" << CVehicle::instance()->pivotAxlePos.easting << CVehicle::instance()->pivotAxlePos.northing;
    BoundaryInterface::instance()->set_isOutOfBounds(true);
    isTurnCreationTooClose = true;
    youTurnPhase = 11;
}

//build the points and path of youturn to be scaled and transformed
void CYouTurn::BuildManualYouLateral(bool isTurnLeft,
                                     CTrack &trk
                                     )
{

    //point on AB line closest to pivot axle point from ABLine PurePursuit
    if (trk.idx() > -1 && trk.gArr.count() > 0)
    {
        if (trk.gArr[trk.idx()].mode == (int)TrackMode::AB)
        {
            isHeadingSameWay = trk.ABLine.isHeadingSameWay;
        }
        else
        {
            isHeadingSameWay = trk.curve.isHeadingSameWay;
        }

        if (isHeadingSameWay == isTurnLeft)
        {
            trk.curve.howManyPathsAway -= 1;
            trk.ABLine.howManyPathsAway -= 1;
        }
        else
        {
            trk.curve.howManyPathsAway += 1;
            trk.ABLine.howManyPathsAway += 1;
        }

    }
}

void CYouTurn::BuildManualYouTurn(bool isTurnRight,
                                  bool isTurnButtonTriggered,
                                  CTrack &trk)
{
    double minTurningRadius = SettingsManager::instance()->vehicle_minTurningRadius();
    double tool_toolWidth = SettingsManager::instance()->vehicle_toolWidth();
    double tool_toolOffset = SettingsManager::instance()->vehicle_toolOffset();
    double tool_toolOverlap = SettingsManager::instance()->vehicle_toolOverlap();

    double head;
    //point on AB line closest to pivot axle point from ABLine PurePursuit
    if (trk.idx() > -1 && trk.gArr.count() > 0)
    {
        if (trk.gArr[trk.idx()].mode == (int)TrackMode::AB)
        {
            rEastYT = trk.ABLine.rEastAB;
            rNorthYT = trk.ABLine.rNorthAB;
            isHeadingSameWay = trk.ABLine.isHeadingSameWay;
            head = trk.ABLine.abHeading;
        }
        else
        {
            rEastYT = trk.curve.rEastCu;
            rNorthYT = trk.curve.rNorthCu;
            isHeadingSameWay = trk.curve.isHeadingSameWay;
            head = trk.curve.manualUturnHeading;
        }
    }
    else return;

    //grab the vehicle widths and offsets
    double turnOffset = (tool_toolWidth - tool_toolOverlap) * rowSkipsWidth + (isTurnRight ? tool_toolOffset * 2.0 : -tool_toolOffset * 2.0);

    CDubins dubYouTurnPath;
    CDubinsTurningRadius = minTurningRadius;

    //if its straight across it makes 2 loops instead so goal is a little lower then start
    if (!isHeadingSameWay) head += 3.14;
    else head -= 0.01;

    //move the start forward 2 meters, this point is critical to formation of uturn
    rEastYT += (sin(head) * 4);
    rNorthYT += (cos(head) * 4);

    //now we have our start point
    Vec3 start(rEastYT, rNorthYT, head);
    Vec3 goal;

    //now we go the other way to turn round
    head -= M_PI;
    if (head < 0) head += glm::twoPI;

    //set up the goal point for Dubins
    goal.heading = head;
    if (isTurnButtonTriggered)
    {
            if (isTurnRight)
            {
                goal.easting = rEastYT - (cos(-head) * turnOffset);
                goal.northing = rNorthYT - (sin(-head) * turnOffset);
            }
            else
            {
                goal.easting = rEastYT + (cos(-head) * turnOffset);
                goal.northing = rNorthYT + (sin(-head) * turnOffset);
            }
    }

    //generate the turn points
    ytList = dubYouTurnPath.GenerateDubins(start, goal);

    // Match C#: set direction then call YouTurnTrigger
    isYouTurnRight = isTurnRight;
    YouTurnTrigger(trk);
}

//determine distance from youTurn guidance line
bool CYouTurn::DistanceFromYouTurnLine( CNMEA &pn)
{
    double maxSteerAngle = SettingsManager::instance()->vehicle_maxSteerAngle();
    double wheelbase = SettingsManager::instance()->vehicle_wheelbase();
    bool vehicle_isStanleyUsed = SettingsManager::instance()->vehicle_isStanleyUsed();

    double vehicle_stanleyDistanceErrorGain = SettingsManager::instance()->vehicle_stanleyDistanceErrorGain();
    double vehicle_stanleyHeadingErrorGain = SettingsManager::instance()->vehicle_stanleyHeadingErrorGain();


    //grab a copy from main - the steer position
    double minDistA = 1000000, minDistB = 1000000;
    int ptCount = ytList.size();

    if (ptCount > 0)
    {
        A = 0;
        B = 1;
        if (vehicle_isStanleyUsed)
        {
            pivot = CVehicle::instance()->steerAxlePos;

            //find the closest 2 points to current fix
            //Start search from max progress minus small lookback
            int searchStartIndex = qMax(0, maxProgressIndexReached - 5);
            for (int t = searchStartIndex; t < ptCount; t++)
            {
                double dist = ((pivot.easting - ytList[t].easting) * (pivot.easting - ytList[t].easting))
                                + ((pivot.northing - ytList[t].northing) * (pivot.northing - ytList[t].northing));
                if (dist < minDistA)
                {
                    minDistB = minDistA;
                    B = A;
                    minDistA = dist;
                    A = t;
                }
                else if (dist < minDistB)
                {
                    minDistB = dist;
                    B = t;
                }
            }

            if (minDistA > 16)
            {
                CompleteYouTurn();
                return false;
            }

            // Check if we have valid indices
            if (A < 0 || A >= ptCount || B < 0 || B >= ptCount || A == B)
            {
                CompleteYouTurn();
                return false;
            }

            //just need to make sure the points continue ascending or heading switches all over the place
            if (A > B)
            {
                int C;
                C = A; A = B; B = C;
            }

            //feed backward to turn slower to keep pivot on
            if (A < 0)
            {
                A = 0;
            }
            if (B < 1)
            {
                B = 1;
            }
            if (B >= ptCount)
            {
                CompleteYouTurn();
                return false;
            }
            B = A + 1;

            // Track maximum progress through the path
            if (A > maxProgressIndexReached)
                maxProgressIndexReached = A;

            // Only complete if we've progressed through at least 50% of the path
            bool hasProgressedEnough = maxProgressIndexReached > (ptCount / 2);

            //return and reset if too far away or end of the line
            if (B >= ptCount - 1 && hasProgressedEnough)
            {
                CompleteYouTurn();
                return false;
            }

            if (uTurnStyle == 1 && CVehicle::instance()->isReverse())
            {
                CompleteYouTurn();
                return true;
            }

            //get the distance from currently active AB line, precalc the norm of line
            double dx = ytList[B].easting - ytList[A].easting;
            double dz = ytList[B].northing - ytList[A].northing;
            if (fabs(dx) < glm::DOUBLE_EPSILON && fabs(dz) < glm::DOUBLE_EPSILON) return false;

            double abHeading = ytList[A].heading;

            //how far from current AB Line is steer point 90 degrees from steer position
            distanceFromCurrentLine = ((dz * pivot.easting) - (dx * pivot.northing) + (ytList[B].easting
                        * ytList[A].northing) - (ytList[B].northing * ytList[A].easting))
                            / sqrt((dz * dz) + (dx * dx));

            //Calc point on ABLine closest to current position and 90 degrees to segment heading
            double U = (((pivot.easting - ytList[A].easting) * dx)
                        + ((pivot.northing - ytList[A].northing) * dz))
                        / ((dx * dx) + (dz * dz));

            //critical point used as start for the uturn path - critical
            rEastYT = ytList[A].easting + (U * dx);
            rNorthYT = ytList[A].northing + (U * dz);

            //the first part of stanley is to extract heading error
            double abFixHeadingDelta = (pivot.heading - abHeading);

            //Fix the circular error - get it from -Pi/2 to Pi/2
            if (abFixHeadingDelta > M_PI) abFixHeadingDelta -= M_PI;
            else if (abFixHeadingDelta < M_PI) abFixHeadingDelta += M_PI;
            if (abFixHeadingDelta > glm::PIBy2) abFixHeadingDelta -= M_PI;
            else if (abFixHeadingDelta < -glm::PIBy2) abFixHeadingDelta += M_PI;

            if(CVehicle::instance()->isReverse()) abFixHeadingDelta *= -1;
            //normally set to 1, less then unity gives less heading error.
            abFixHeadingDelta *= vehicle_stanleyDistanceErrorGain;
            if (abFixHeadingDelta > 0.74) abFixHeadingDelta = 0.74;
            if (abFixHeadingDelta < -0.74) abFixHeadingDelta = -0.74;

            //the non linear distance error part of stanley
            steerAngleYT = atan((distanceFromCurrentLine * vehicle_stanleyDistanceErrorGain) / ((fabs(CVehicle::instance()->avgSpeed()) * 0.277777) + 1));

            //clamp it to max 42 degrees
            if (steerAngleYT > 0.74) steerAngleYT = 0.74;
            if (steerAngleYT < -0.74) steerAngleYT = -0.74;

            //add them up and clamp to max in vehicle settings
            steerAngleYT = glm::toDegrees((steerAngleYT + abFixHeadingDelta * CVehicle::instance()->uturnCompensation) * -1.0);
            if (steerAngleYT < -maxSteerAngle) steerAngleYT = -maxSteerAngle;
            if (steerAngleYT > maxSteerAngle) steerAngleYT = maxSteerAngle;
        }
        else
        {
            pivot = CVehicle::instance()->pivotAxlePos;

            //find the closest 2 points to current fix
            //Start search from max progress minus small lookback
            int searchStartIndex = qMax(0, maxProgressIndexReached - 5);
            for (int t = searchStartIndex; t < ptCount; t++)
            {
                double dist = ((pivot.easting - ytList[t].easting) * (pivot.easting - ytList[t].easting))
                                + ((pivot.northing - ytList[t].northing) * (pivot.northing - ytList[t].northing));
                if (dist < minDistA)
                {
                    minDistB = minDistA;
                    B = A;
                    minDistA = dist;
                    A = t;
                }
                else if (dist < minDistB)
                {
                    minDistB = dist;
                    B = t;
                }
            }

            // Check if we have valid indices
            if (A < 0 || A >= ptCount || B < 0 || B >= ptCount || A == B)
            {
                CompleteYouTurn();
                return false;
            }

            //just need to make sure the points continue ascending or heading switches all over the place
            if (A > B)
            {
                int C;
                C = A; A = B; B = C;
            }

            onA = A;

            // Track maximum progress through the path
            if (A > maxProgressIndexReached)
                maxProgressIndexReached = A;

            double distancePiv = glm::Distance(ytList[A], pivot);

            // Only complete if we've progressed through at least 50% of the path
            bool hasProgressedEnough = maxProgressIndexReached > (ptCount / 2);

            if (((A > 0 && distancePiv > 2) || (B >= ptCount - 1)) && hasProgressedEnough)
            {
                CompleteYouTurn();
                return false;
            }

            //get the distance from currently active AB line
            double dx = ytList[B].easting - ytList[A].easting;
            double dz = ytList[B].northing - ytList[A].northing;
            if (fabs(dx) < glm::DOUBLE_EPSILON && fabs(dz) < glm::DOUBLE_EPSILON) return false;

            //how far from current AB Line is fix
            distanceFromCurrentLine = ((dz * pivot.easting) - (dx * pivot.northing) + (ytList[B].easting
                        * ytList[A].northing) - (ytList[B].northing * ytList[A].easting))
                            / sqrt((dz * dz) + (dx * dx));

            // ** Pure pursuit ** - calc point on ABLine closest to current position
            double U = (((pivot.easting - ytList[A].easting) * dx)
                        + ((pivot.northing - ytList[A].northing) * dz))
                        / ((dx * dx) + (dz * dz));

            rEastYT = ytList[A].easting + (U * dx);
            rNorthYT = ytList[A].northing + (U * dz);

            //sharp turns on you turn.
            //update base on autosteer settings and distance from line
            double goalPointDistance = CVehicle::instance()->UpdateGoalPointDistance();

            isHeadingSameWay = true;
            bool reverseHeading = !CVehicle::instance()->isReverse();

            int count = reverseHeading ? 1 : -1;
            Vec3 start(rEastYT, rNorthYT, 0);
            double distSoFar = 0;

            for (int i = reverseHeading ? B : A; i < ptCount && i >= 0; i += count)
            {
                // used for calculating the length squared of next segment.
                double tempDist = glm::Distance(start, ytList[i]);

                //will we go too far?
                if ((tempDist + distSoFar) > goalPointDistance)
                {
                    double j = (goalPointDistance - distSoFar) / tempDist; // the remainder to yet travel

                    goalPointYT.easting = (((1 - j) * start.easting) + (j * ytList[i].easting));
                    goalPointYT.northing = (((1 - j) * start.northing) + (j * ytList[i].northing));
                    break;
                }
                else distSoFar += tempDist;

                start = ytList[i];

                if (i == ptCount - 1)//goalPointDistance is longer than remaining u-turn
                {
                    CompleteYouTurn();
                    return false;
                }

                if (uTurnStyle == 1 && pt3Phase == 0 && CVehicle::instance()->isReverse())
                {
                    CompleteYouTurn();
                    return false;
                }
            }

            //calc "D" the distance from pivot axle to lookahead point
            double goalPointDistanceSquared = glm::DistanceSquared(goalPointYT.northing, goalPointYT.easting, pivot.northing, pivot.easting);

            //calculate the the delta x in local coordinates and steering angle degrees based on wheelbase
            double localHeading = glm::twoPI - CVehicle::instance()->fixHeading();
            ppRadiusYT = goalPointDistanceSquared / (2 * (((goalPointYT.easting - pivot.easting) * cos(localHeading)) + ((goalPointYT.northing - pivot.northing) * sin(localHeading))));

            steerAngleYT = glm::toDegrees(atan(2 * (((goalPointYT.easting - pivot.easting) * cos(localHeading))
                                                        + ((goalPointYT.northing - pivot.northing) * sin(localHeading))) * wheelbase / goalPointDistanceSquared));

            steerAngleYT *= CVehicle::instance()->uturnCompensation;

            if (steerAngleYT < -maxSteerAngle) steerAngleYT = -maxSteerAngle;
            if (steerAngleYT > maxSteerAngle) steerAngleYT = maxSteerAngle;

            if (ppRadiusYT < -500) ppRadiusYT = -500;
            if (ppRadiusYT > 500) ppRadiusYT = 500;

            radiusPointYT.easting = pivot.easting + (ppRadiusYT * cos(localHeading));
            radiusPointYT.northing = pivot.northing + (ppRadiusYT * sin(localHeading));

            //distance is negative if on left, positive if on right
            if (!isHeadingSameWay)
                distanceFromCurrentLine *= -1.0;
        }

        //used for smooth mode
        CVehicle::instance()->set_modeActualXTE ( (distanceFromCurrentLine));

        //Convert to centimeters
        CVehicle::instance()->set_guidanceLineDistanceOff ((short)glm::roundMidAwayFromZero(distanceFromCurrentLine * 1000.0));
        CVehicle::instance()->guidanceLineSteerAngle = (short)(steerAngleYT * 100);
        return true;
    }
    else
    {
        CompleteYouTurn();
        return false;
    }
}

