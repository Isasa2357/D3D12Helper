#pragma once
#include "Keyer.hpp"
#include <cmath>

struct KeyControl {
    const wchar_t* label;
    const char* jsonName;
    int maximum;
    int unitsPerValue;
    float BinaryKeySettings::*field;

    int Position(const BinaryKeySettings& settings) const {
        return static_cast<int>(std::lround(settings.*field * unitsPerValue));
    }
    void Set(BinaryKeySettings& settings, int value) const {
        settings.*field = static_cast<float>(value) / unitsPerValue;
    }
};
struct KeyMethod {
    BinaryKeyMethod method;
    const char* id;
    const wchar_t* label;
    KeyControl first, second;
};
inline constexpr KeyMethod methods[] = {
    {BinaryKeyMethod::HueDominance, "hue_dominance", L"Hue + channel excess",
        {L"Hue half-angle (degrees)", "hue_half_angle_deg", 60, 1, &BinaryKeySettings::hueDegrees},
        {L"Minimum excess (0-255)", "minimum_excess_u8", 255, 255, &BinaryKeySettings::minExcess}},
    {BinaryKeyMethod::ChannelDifference, "channel_difference", L"Screen channel difference",
        {L"Minimum screen strength (%)", "minimum_screen_percent", 100, 100, &BinaryKeySettings::screenFraction},
        {L"Other-channel balance (%)", "balance_percent", 100, 100, &BinaryKeySettings::balance}},
    {BinaryKeyMethod::FilteredChroma, "filtered_chroma", L"OBS-style CbCr distance",
        {L"CbCr radius (x 0.001)", "similarity_thousandths", 1000, 1000, &BinaryKeySettings::similarity},
        {L"Neighborhood influence (%)", "neighbor_percent", 100, 100, &BinaryKeySettings::neighborWeight}},
    {BinaryKeyMethod::Polyhedron, "rgb_polyhedron", L"RGB polyhedron",
        {L"RGB hull radius (0-255)", "radius_u8", 255, 255, &BinaryKeySettings::rgbRadius},
        {L"Foreground protection (%)", "protection_percent", 100, 100, &BinaryKeySettings::protection}},
    {BinaryKeyMethod::LocalUnmix, "local_unmix", L"Local color unmixing",
        {L"Minimum background fraction (%)", "minimum_background_percent", 100, 100, &BinaryKeySettings::minBackgroundWeight},
        {L"Maximum RGB residual (0-255)", "maximum_residual_u8", 255, 255, &BinaryKeySettings::maxResidual}}
};
