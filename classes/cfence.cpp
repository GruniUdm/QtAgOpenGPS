#include "cboundary.h"
#include "glm.h"
#include "glutils.h"
#include "classes/settingsmanager.h"
#include "cvehicle.h"
#include "modulecomm.h"
#include "qmlutil.h"
#include "boundaryinterface.h"

/*************/
/* CFence.cs */
/*************/
bool CBoundary::IsPointInsideFenceArea(Vec3 testPoint) const
{
    //first where are we, must be inside outer and outside of inner geofence non drive thru turn borders
    if (glm::IsPointInPolygon(bndList[0].fenceLineEar,testPoint))
    {
        for (int i = 1; i < bndList.count(); i++)
        {
            //make sure not inside a non drivethru boundary
            //if (bndList[i].isDriveThru) continue;
            if (glm::IsPointInPolygon(bndList[i].fenceLineEar,testPoint))
            {
                return false;
            }
        }
        //we are safely inside outer, outside inner boundaries
        return true;
    }
    return false;
}


bool CBoundary::IsPointInsideFenceArea(Vec2 testPoint) const
{
    //first where are we, must be inside outer and outside of inner geofence non drive thru turn borders
    if (glm::IsPointInPolygon(bndList[0].fenceLineEar,testPoint))
    {
        for (int i = 1; i < bndList.count(); i++)
        {
            //make sure not inside a non drivethru boundary
            //if (bndList[i].isDriveThru) continue;
            if (glm::IsPointInPolygon(bndList[i].fenceLineEar,testPoint))
            {
                return false;
            }
        }
        //we are safely inside outer, outside inner boundaries
        return true;
    }
    return false;

}


