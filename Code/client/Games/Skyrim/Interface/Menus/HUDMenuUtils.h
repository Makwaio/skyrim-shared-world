#pragma once

namespace HUDMenuUtils
{
bool WorldPtToScreenPt3(const NiPoint3& aWorldPt, NiPoint3& aScreenPt);
// The camera those points go through, four rows of four
const float (*GetWorldToCam())[4];
}
