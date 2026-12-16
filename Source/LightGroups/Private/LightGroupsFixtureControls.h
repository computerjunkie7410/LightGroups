#pragma once

#include "CoreMinimal.h"

class UFGInteractWidget;
class UImage;
class UUserWidget;
class UWidget;
struct FLightSourceControlData;

namespace LightGroups::FixtureControls
{
    inline constexpr int32 PresetCount = 7;
    extern const FName IntensityField;

    const FLinearColor* FindPaletteColor(UFGInteractWidget& Window, int32 Index);
    UUserWidget* FindSwatch(UFGInteractWidget& Window, int32 Index);
    UWidget* FindPresetToggle(UFGInteractWidget& Window, int32 Slot);
    bool SetPalette(UFGInteractWidget& Window, const TArray<FLinearColor>& SharedColors);

    float ToLeverPosition(float Intensity);
    FText FormatIntensity(float Intensity);
    void SetPreviewOrbIntensity(UImage& Orb, const FLinearColor& Color, float Intensity);

    bool RefreshSettings(UFGInteractWidget& Window, const FLightSourceControlData& Actual, bool bForce);
    void RefreshPresetSelection(UFGInteractWidget& Window, int32 SelectedSlot);
    void RefreshStandby(UFGInteractWidget& Window, bool bPaused);
    void SyncLockedFixtureIntensity(UFGInteractWidget& Window, const FLightSourceControlData& Actual);
    void RenderPreviewColor(UFGInteractWidget& Window, int32 SlotIndex);
}
