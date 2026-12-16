#include "LightGroupsFixtureControls.h"

#include "Buildables/FGBuildableLightSource.h"
#include "Components/EditableText.h"
#include "Components/Image.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "LightGroupsProbeState.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UI/FGInteractWidget.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace LightGroups::FixtureControls
{
    const FName IntensityField(TEXT("FGEditableText_120"));

    namespace
    {
        const FArrayProperty* FindPaletteProperty(const UFGInteractWidget& Window)
        {
            const FArrayProperty* Colors = FindFProperty<FArrayProperty>(Window.GetClass(), TEXT("mColorArray"));
            const FStructProperty* Entry = Colors ? CastField<FStructProperty>(Colors->Inner) : nullptr;
            return Entry && Entry->Struct == TBaseStructure<FLinearColor>::Get() ? Colors : nullptr;
        }

        void SetSwatchColor(UFGInteractWidget& Window, int32 Index, const FLinearColor& Color)
        {
            UUserWidget* Swatch = FindSwatch(Window, Index);
            UFunction* SetColor = Swatch ? Swatch->FindFunction(TEXT("SetColor")) : nullptr;
            const FStructProperty* Input = SetColor ? FindFProperty<FStructProperty>(SetColor, TEXT("mColor")) : nullptr;
            if (Input && Input->Struct == TBaseStructure<FLinearColor>::Get() && SetColor->NumParms == 1)
            {
                FStructOnScope Params(SetColor);
                *Input->ContainerPtrToValuePtr<FLinearColor>(Params.GetStructMemory()) = Color;
                Swatch->ProcessEvent(SetColor, Params.GetStructMemory());
            }
        }

        const FNumericProperty* FindNormalizedIntensity(const UFGInteractWidget& Window)
        {
            const FNumericProperty* Property = FindFProperty<FNumericProperty>(Window.GetClass(), TEXT("mNormalizedIntensity"));
            return Property && Property->IsFloatingPoint() ? Property : nullptr;
        }

        void SetLeverPosition(USlider& Slider, float Position)
        {
            // Programmatic slider updates must not run the stock user-edit callback.
            TGuardValue<FOnFloatValueChangedEvent> SuppressEdit(Slider.OnValueChanged, FOnFloatValueChangedEvent());
            Slider.SetValue(Position);
        }

        void CallRefreshEvent(UFGInteractWidget& Window, FName Name)
        {
            if (UFunction* Function = Window.FindFunction(Name); Function && Function->ParmsSize == 0)
            {
                Window.ProcessEvent(Function, nullptr);
            }
        }

        template<typename PropertyType>
        const PropertyType* FindRefreshInput(UFunction* Function, FName ParameterName)
        {
            const PropertyType* Input = Function ? FindFProperty<PropertyType>(Function, ParameterName) : nullptr;
            return Input && Function->NumParms == 1 && Input->HasAnyPropertyFlags(CPF_Parm)
                && !Input->HasAnyPropertyFlags(CPF_OutParm | CPF_ReturnParm) ? Input : nullptr;
        }

        void SetToggleSelected(UWidget* Toggle, bool bSelected)
        {
            UFunction* SetSelected = Toggle ? Toggle->FindFunction(TEXT("SetIsSelected")) : nullptr;
            const FBoolProperty* Selected = SetSelected ? FindFProperty<FBoolProperty>(SetSelected, TEXT("mIsSelected")) : nullptr;
            const FBoolProperty* PlayAudio = SetSelected ? FindFProperty<FBoolProperty>(SetSelected, TEXT("mPlayAudio")) : nullptr;
            if (Selected && PlayAudio && SetSelected->NumParms == 2)
            {
                FStructOnScope Arguments(SetSelected);
                Selected->SetPropertyValue_InContainer(Arguments.GetStructMemory(), bSelected);
                PlayAudio->SetPropertyValue_InContainer(Arguments.GetStructMemory(), false);
                Toggle->ProcessEvent(SetSelected, Arguments.GetStructMemory());
            }
        }
    }

    const FLinearColor* FindPaletteColor(UFGInteractWidget& Window, int32 Index)
    {
        const FArrayProperty* Colors = FindPaletteProperty(Window);
        if (!Colors)
        {
            return nullptr;
        }
        FScriptArrayHelper Palette(Colors, Colors->ContainerPtrToValuePtr<void>(&Window));
        return Palette.IsValidIndex(Index) ? reinterpret_cast<const FLinearColor*>(Palette.GetRawPtr(Index)) : nullptr;
    }

    UUserWidget* FindSwatch(UFGInteractWidget& Window, int32 Index)
    {
        return Cast<UUserWidget>(Window.GetWidgetFromName(FName(*FString::Printf(TEXT("ColorPreview_%d"), Index))));
    }

    float ToLeverPosition(float Intensity)
    {
        const float Range = FLightGroupsSavedGroup::MaxIntensity - FLightGroupsSavedGroup::MinIntensity;
        return FMath::Clamp((Intensity - FLightGroupsSavedGroup::MinIntensity) / Range, 0.f, 1.f);
    }

    FText FormatIntensity(float Intensity)
    {
        FNumberFormattingOptions WholePercent = FNumberFormattingOptions::DefaultNoGrouping();
        WholePercent.SetMaximumFractionalDigits(0);
        return FText::AsPercent(Intensity, &WholePercent);
    }

    void SetPreviewOrbIntensity(UImage& Orb, const FLinearColor& Color, float Intensity)
    {
        if (UMaterialInstanceDynamic* Material = Orb.GetDynamicMaterial())
        {
            const FLinearColor Tint(Color.R * Intensity, Color.G * Intensity, Color.B * Intensity, Color.A);
            if (!Material->K2_GetVectorParameterValue(TEXT("Color")).Equals(Tint))
            {
                Material->SetVectorParameterValue(TEXT("Color"), Tint);
            }
        }
    }

    bool SetPalette(UFGInteractWidget& Window, const TArray<FLinearColor>& SharedColors)
    {
        const FArrayProperty* Colors = FindPaletteProperty(Window);
        if (!Colors)
        {
            return false;
        }

        FScriptArrayHelper Palette(Colors, Colors->ContainerPtrToValuePtr<void>(&Window));
        Palette.Resize(SharedColors.Num());
        for (int32 Index = 0; Index < SharedColors.Num(); ++Index)
        {
            *reinterpret_cast<FLinearColor*>(Palette.GetRawPtr(Index)) = SharedColors[Index];
            SetSwatchColor(Window, Index, SharedColors[Index]);
        }
        return true;
    }

    UWidget* FindPresetToggle(UFGInteractWidget& Window, int32 Slot)
    {
        return Window.GetWidgetFromName(FName(*FString::Printf(TEXT("mColor_%d"), Slot)));
    }

    void RefreshPresetSelection(UFGInteractWidget& Window, int32 SelectedSlot)
    {
        if (const FIntProperty* CurrentSlot = FindFProperty<FIntProperty>(Window.GetClass(), TEXT("mCurrentColorSlot")))
        {
            CurrentSlot->SetPropertyValue_InContainer(&Window, SelectedSlot);
        }
        CallRefreshEvent(Window, TEXT("UpdateColorSelector"));
        for (int32 Slot = 0; Slot < PresetCount; ++Slot)
        {
            SetToggleSelected(FindPresetToggle(Window, Slot), Slot == SelectedSlot);
        }
    }

    void RefreshStandby(UFGInteractWidget& Window, bool bPaused)
    {
        UWidget* Standby = Window.GetWidgetFromName(TEXT("mStandbyButton"));
        UFunction* SetBrush = Standby ? Standby->FindFunction(TEXT("SetStandbyButtonBrush")) : nullptr;
        if (!SetBrush)
        {
            return;
        }
        FStructOnScope Arguments(SetBrush);
        for (TFieldIterator<FBoolProperty> Field(SetBrush); Field; ++Field)
        {
            if (Field->HasAnyPropertyFlags(CPF_Parm) && !Field->HasAnyPropertyFlags(CPF_OutParm))
            {
                Field->SetPropertyValue_InContainer(Arguments.GetStructMemory(), bPaused);
                Standby->ProcessEvent(SetBrush, Arguments.GetStructMemory());
                return;
            }
        }
    }

    bool RefreshSettings(UFGInteractWidget& Window, const FLightSourceControlData& Actual, bool bForce)
    {
        static const FName ControlDataName(TEXT("mControlData"));
        const FStructProperty* ControlData = FindFProperty<FStructProperty>(Window.GetClass(), ControlDataName);
        if (!ControlData || ControlData->Struct != FLightSourceControlData::StaticStruct())
        {
            return false;
        }

        auto& Cached = *ControlData->ContainerPtrToValuePtr<FLightSourceControlData>(&Window);
        if (!bForce && FMath::IsNearlyEqual(Cached.Intensity, Actual.Intensity)
            && Cached.IsTimeOfDayAware == Actual.IsTimeOfDayAware && Cached.ColorSlotIndex == Actual.ColorSlotIndex)
        {
            return false;
        }
        Cached = Actual;

        // The stock Blueprint maps lever travel 0–1 to effective light intensity 10–100%.
        const float LeverPosition = ToLeverPosition(Actual.Intensity);
        if (const FNumericProperty* Normalized = FindNormalizedIntensity(Window))
        {
            Normalized->SetFloatingPointPropertyValue(Normalized->ContainerPtrToValuePtr<void>(&Window), LeverPosition);
        }
        if (USlider* Slider = Cast<USlider>(Window.GetWidgetFromName(TEXT("mIntensitySlider"))))
        {
            SetLeverPosition(*Slider, LeverPosition);
        }
        if (UFunction* Intensity = Window.FindFunction(TEXT("UpdatePreviewIntensity")))
        {
            const FNumericProperty* Input = FindRefreshInput<FNumericProperty>(Intensity, TEXT("Intensity"));
            if (Input && Input->IsFloatingPoint())
            {
                FStructOnScope Arguments(Intensity);
                Input->SetFloatingPointPropertyValue(Input->ContainerPtrToValuePtr<void>(Arguments.GetStructMemory()), LeverPosition);
                Window.ProcessEvent(Intensity, Arguments.GetStructMemory());
            }
        }
        CallRefreshEvent(Window, TEXT("UpdateIntensitySelector"));

        if (UFunction* NightMode = Window.FindFunction(TEXT("UpdatePreviewNightMode")))
        {
            if (const FBoolProperty* Input = FindRefreshInput<FBoolProperty>(NightMode, TEXT("NightModeOn")))
            {
                FStructOnScope Arguments(NightMode);
                Input->SetPropertyValue_InContainer(Arguments.GetStructMemory(), Actual.IsTimeOfDayAware);
                Window.ProcessEvent(NightMode, Arguments.GetStructMemory());
            }
        }
        CallRefreshEvent(Window, TEXT("UpdateNightModeSelector"));
        SetToggleSelected(Window.GetWidgetFromName(TEXT("mNightOnlyMode")), Actual.IsTimeOfDayAware);
        return true;
    }

    void SyncLockedFixtureIntensity(UFGInteractWidget& Window, const FLightSourceControlData& Actual)
    {
        const FText Percentage = FormatIntensity(Actual.Intensity);
        UEditableText* Field = Cast<UEditableText>(Window.GetWidgetFromName(IntensityField));
        UTextBlock* Preview = Cast<UTextBlock>(Window.GetWidgetFromName(TEXT("mSelectedIntensity")));
        USlider* Slider = Cast<USlider>(Window.GetWidgetFromName(TEXT("mIntensitySlider")));
        if (Field && !Field->GetText().EqualTo(Percentage))
        {
            Field->SetText(Percentage);
        }
        if (Preview && !Preview->GetText().EqualTo(Percentage))
        {
            Preview->SetText(Percentage);
        }
        const float LeverPosition = ToLeverPosition(Actual.Intensity);
        if (Slider && !FMath::IsNearlyEqual(Slider->GetValue(), LeverPosition))
        {
            SetLeverPosition(*Slider, LeverPosition);
        }
        if (const FLinearColor* Color = FindPaletteColor(Window, Actual.ColorSlotIndex))
        {
            if (UImage* Orb = Cast<UImage>(Window.GetWidgetFromName(TEXT("mPreview"))))
            {
                SetPreviewOrbIntensity(*Orb, *Color, Actual.Intensity);
            }
        }
    }

    void RenderPreviewColor(UFGInteractWidget& Window, int32 SlotIndex)
    {
        static const FName UpdateColor(TEXT("UpdatePreviewColor"));
        static const FName UpdateMaterial(TEXT("UpdatePreviewMaterial"));
        static const FName IndexName(TEXT("Index"));
        UFunction* PreviewColor = Window.FindFunction(UpdateColor);
        UFunction* PreviewMaterial = Window.FindFunction(UpdateMaterial);
        const FIntProperty* Index = PreviewColor ? FindFProperty<FIntProperty>(PreviewColor, IndexName) : nullptr;
        if (!Index || !Index->HasAnyPropertyFlags(CPF_Parm) || PreviewColor->NumParms != 1
            || !PreviewMaterial || PreviewMaterial->ParmsSize != 0)
        {
            return;
        }

        FStructOnScope ColorArguments(PreviewColor);
        Index->SetPropertyValue_InContainer(ColorArguments.GetStructMemory(), SlotIndex);
        Window.ProcessEvent(PreviewColor, ColorArguments.GetStructMemory());
        Window.ProcessEvent(PreviewMaterial, nullptr);
    }
}
