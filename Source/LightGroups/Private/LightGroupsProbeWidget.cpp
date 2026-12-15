#include "LightGroupsProbeWidget.h"
#include "LightGroupsRemoteCallObject.h"
#include "FGPlayerController.h"

#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ComboBoxString.h"
#include "Components/Image.h"
#include "Components/HorizontalBox.h"
#include "Components/NamedSlot.h"
#include "Components/NativeWidgetHost.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "FGBuildableSubsystem.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"
#include "LightGroupsProbeCommand.h"
#include "LightGroupsDraftButton.h"
#include "LightGroupsManagerWidget.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/DefaultValueHelper.h"
#include "Styling/CoreStyle.h"
#include "TimerManager.h"
#include "UI/FGInteractWidget.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "LightGroupsProbe"

namespace
{
    constexpr float FixturePanelWidth = 408.f;
    constexpr float FixtureDropdownHeight = 32.f;
    constexpr float LightBodyWidth = 848.f;
    constexpr float LightBodyHeight = 728.f;
    constexpr float ManagerInset = 6.f;
    constexpr float ManagerColumnGap = 6.f;
    constexpr float DraftBodyWidth = LightBodyWidth - 2.f * ManagerInset
        - ULightGroupsManagerWidget::GroupListWidth - ManagerColumnGap;
    constexpr float FooterScale = LightBodyWidth / DraftBodyWidth;
    const FName IntensityField(TEXT("FGEditableText_120"));
    const FName NormalizedIntensityName(TEXT("mNormalizedIntensity"));
    const FSlateRoundedBoxBrush ManagerSurface(FLinearColor::FromSRGBColor(FColor(57, 57, 57)), 5.f);
    const FLinearColor SatisfactoryOrange = FLinearColor::FromSRGBColor(FColor(232, 150, 67));
    const FLinearColor SelectedTabGray = FLinearColor::FromSRGBColor(FColor(120, 120, 120));
    const FLinearColor UnselectedTabGray = FLinearColor::FromSRGBColor(FColor(61, 61, 61));

    FSlateFontInfo FindClipboardLabelFont(const UFGInteractWidget& Fixture, const FSlateFontInfo& Fallback)
    {
        const UUserWidget* Clipboard = Cast<UUserWidget>(Fixture.GetWidgetFromName(TEXT("mCopyPasteButtons")));
        const UUserWidget* Copy = Clipboard ? Cast<UUserWidget>(Clipboard->GetWidgetFromName(TEXT("mCopyButton"))) : nullptr;
        const UTextBlock* Label = Copy ? Cast<UTextBlock>(Copy->GetWidgetFromName(TEXT("mTextObject"))) : nullptr;
        return Label ? Label->GetFont() : Fallback;
    }

    UImage* AddTabBackground(UButton& Button)
    {
        UWidget* Content = Button.GetContent();
        const UButtonSlot* OriginalSlot = Content ? Cast<UButtonSlot>(Content->Slot) : nullptr;
        if (!OriginalSlot)
        {
            return nullptr;
        }
        const FMargin Padding = OriginalSlot->GetPadding();
        const EHorizontalAlignment HorizontalAlignment = OriginalSlot->GetHorizontalAlignment();
        const EVerticalAlignment VerticalAlignment = OriginalSlot->GetVerticalAlignment();

        UOverlay* Layers = NewObject<UOverlay>(&Button);
        UImage* Background = NewObject<UImage>(Layers);
        // Keep the selection fill independent of the Blueprint's button style updates.
        Background->SetBrush(FSlateColorBrush(FLinearColor::White));
        Background->SetDesiredSizeOverride(FVector2D::ZeroVector);
        Background->SetVisibility(ESlateVisibility::HitTestInvisible);
        UOverlaySlot* BackgroundSlot = Layers->AddChildToOverlay(Background);
        BackgroundSlot->SetHorizontalAlignment(HAlign_Fill);
        BackgroundSlot->SetVerticalAlignment(VAlign_Fill);

        Button.SetContent(nullptr);
        UOverlaySlot* ContentSlot = Layers->AddChildToOverlay(Content);
        ContentSlot->SetPadding(Padding);
        ContentSlot->SetHorizontalAlignment(HorizontalAlignment);
        ContentSlot->SetVerticalAlignment(VerticalAlignment);
        UButtonSlot* LayersSlot = CastChecked<UButtonSlot>(Button.SetContent(Layers));
        LayersSlot->SetPadding(FMargin(0.f));
        LayersSlot->SetHorizontalAlignment(HAlign_Fill);
        LayersSlot->SetVerticalAlignment(VAlign_Fill);
        return Background;
    }

    FLinearColor* FindPaletteColor(UFGInteractWidget& Window, int32 Index)
    {
        const FArrayProperty* Colors = FindFProperty<FArrayProperty>(Window.GetClass(), TEXT("mColorArray"));
        const FStructProperty* Entry = Colors ? CastField<FStructProperty>(Colors->Inner) : nullptr;
        if (!Entry || Entry->Struct != TBaseStructure<FLinearColor>::Get())
        {
            return nullptr;
        }
        FScriptArrayHelper Palette(Colors, Colors->ContainerPtrToValuePtr<void>(&Window));
        return Palette.IsValidIndex(Index) ? reinterpret_cast<FLinearColor*>(Palette.GetRawPtr(Index)) : nullptr;
    }

    UUserWidget* FindSwatch(UFGInteractWidget& Window, int32 Index)
    {
        return Cast<UUserWidget>(Window.GetWidgetFromName(FName(*FString::Printf(TEXT("ColorPreview_%d"), Index))));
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
        const FNumericProperty* Property = FindFProperty<FNumericProperty>(Window.GetClass(), NormalizedIntensityName);
        return Property && Property->IsFloatingPoint() ? Property : nullptr;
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

    void SetLeverPosition(USlider& Slider, float Position)
    {
        // Programmatic slider updates must not run the stock user-edit callback.
        TGuardValue<FOnFloatValueChangedEvent> SuppressEdit(Slider.OnValueChanged, FOnFloatValueChangedEvent());
        Slider.SetValue(Position);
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

    void StyleGroupDropdown(UComboBoxString& Dropdown)
    {
        const UWidgetBlueprintGeneratedClass* NativeClass = Cast<UWidgetBlueprintGeneratedClass>(LoadClass<UUserWidget>(
            nullptr, TEXT("/Game/FactoryGame/Interface/UI/Menu/Options/BPW_Options_DropdownBox_Dynamic.BPW_Options_DropdownBox_Dynamic_C")));
        UWidgetTree* Tree = NativeClass ? NativeClass->GetWidgetTreeArchetype() : nullptr;
        const UComboBoxString* Template = Tree ? Cast<UComboBoxString>(Tree->FindWidget(TEXT("mDropdownBox"))) : nullptr;
        FComboBoxStyle Style = Template ? Template->GetWidgetStyle() : Dropdown.GetWidgetStyle();
        if (Template)
        {
            Dropdown.SetItemStyle(Template->GetItemStyle());
        }
        // UComboBoxString exposes these construction-time properties without setters.
        PRAGMA_DISABLE_DEPRECATION_WARNINGS
        Dropdown.Font = Template ? Template->GetFont() : Dropdown.GetFont();
        Dropdown.Font.Size = 12;
        Dropdown.ForegroundColor = FSlateColor(FLinearColor::White);
        PRAGMA_ENABLE_DEPRECATION_WARNINGS
        if (const UImage* Caret = Tree ? Cast<UImage>(Tree->FindWidget(TEXT("mCaret"))) : nullptr)
        {
            Style.ComboButtonStyle.DownArrowImage = Caret->GetBrush();
            Style.ComboButtonStyle.DownArrowImage.ImageSize = FVector2D(10.f, 8.f);
        }
        FButtonStyle& Button = Style.ComboButtonStyle.ButtonStyle;
        Button.SetNormal(FSlateRoundedBoxBrush(FLinearColor::FromSRGBColor(FColor(55, 55, 55)), 4.f,
            FLinearColor::FromSRGBColor(FColor(90, 90, 90)), 1.f));
        Button.SetHovered(FSlateRoundedBoxBrush(SatisfactoryOrange, 4.f));
        Button.SetPressed(FSlateRoundedBoxBrush(FLinearColor::FromSRGBColor(FColor(190, 113, 44)), 4.f));
        Button.SetNormalPadding(FMargin(0.f));
        Button.SetPressedPadding(FMargin(0.f));
        Dropdown.SetWidgetStyle(Style);
        Dropdown.SetContentPadding(FMargin(10.f, 5.f));
        Dropdown.SetHasDownArrow(true);
        Dropdown.SetEnableGamepadNavigationMode(true);
    }

    void CallRefreshEvent(UFGInteractWidget& Window, FName Name)
    {
        if (UFunction* Function = Window.FindFunction(Name); Function && Function->ParmsSize == 0)
        {
            Window.ProcessEvent(Function, nullptr);
        }
    }

    void RefreshPresetSelection(UFGInteractWidget& Window, int32 SelectedSlot)
    {
        if (const FIntProperty* CurrentSlot = FindFProperty<FIntProperty>(Window.GetClass(), TEXT("mCurrentColorSlot")))
        {
            CurrentSlot->SetPropertyValue_InContainer(&Window, SelectedSlot);
        }
        CallRefreshEvent(Window, TEXT("UpdateColorSelector"));
        for (int32 Slot = 0; Slot < 7; ++Slot)
        {
            UWidget* Toggle = Window.GetWidgetFromName(FName(*FString::Printf(TEXT("mColor_%d"), Slot)));
            UFunction* SetSelected = Toggle ? Toggle->FindFunction(TEXT("SetIsSelected")) : nullptr;
            const FBoolProperty* Selected = SetSelected ? FindFProperty<FBoolProperty>(SetSelected, TEXT("mIsSelected")) : nullptr;
            const FBoolProperty* PlayAudio = SetSelected ? FindFProperty<FBoolProperty>(SetSelected, TEXT("mPlayAudio")) : nullptr;
            if (Selected && PlayAudio && SetSelected->NumParms == 2)
            {
                FStructOnScope Args(SetSelected);
                Selected->SetPropertyValue_InContainer(Args.GetStructMemory(), Slot == SelectedSlot);
                PlayAudio->SetPropertyValue_InContainer(Args.GetStructMemory(), false);
                Toggle->ProcessEvent(SetSelected, Args.GetStructMemory());
            }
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

    template<typename PropertyType>
    const PropertyType* FindRefreshInput(UFunction* Function, FName ParameterName)
    {
        const PropertyType* Input = Function ? FindFProperty<PropertyType>(Function, ParameterName) : nullptr;
        return Input && Function->NumParms == 1 && Input->HasAnyPropertyFlags(CPF_Parm)
            && !Input->HasAnyPropertyFlags(CPF_OutParm | CPF_ReturnParm) ? Input : nullptr;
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
        UE_LOG(LogLightGroupsProbe, Display, TEXT("Group-controlled fixture display: effective=%.3f lever=%.3f field=%s preview=%s"),
            Actual.Intensity, Slider ? Slider->GetValue() : -1.f, Field ? *Field->GetText().ToString() : TEXT("<missing>"),
            Preview ? *Preview->GetText().ToString() : TEXT("<missing>"));
    }
}

TSharedRef<SWidget> ULightGroupsProbeWidget::RebuildWidget()
{
    GroupDropdown = NewObject<UComboBoxString>(this);
    StyleGroupDropdown(*GroupDropdown);
    GroupDropdown->OnSelectionChanged.AddUniqueDynamic(this, &ULightGroupsProbeWidget::OnGroupSelected);
    GroupDropdown->OnOpening.AddUniqueDynamic(this, &ULightGroupsProbeWidget::RefreshGroupSelection);
    GroupOptions.Reset();

    ClearGroupButton = NewObject<UButton>(this);
    ClearGroupButton->SetStyle(GroupDropdown->GetWidgetStyle().ComboButtonStyle.ButtonStyle);
    ClearGroupButton->OnClicked.AddUniqueDynamic(this, &ULightGroupsProbeWidget::OnClearGroup);
    UTextBlock* ClearLabel = NewObject<UTextBlock>(ClearGroupButton);
    ClearLabel->SetText(LOCTEXT("ClearGroup", "Clear"));
    ClearLabel->SetFont(GroupDropdown->GetFont());
    ClearLabel->SetColorAndOpacity(FSlateColor(FLinearColor::White));
    UButtonSlot* ClearSlot = CastChecked<UButtonSlot>(ClearGroupButton->SetContent(ClearLabel));
    ClearSlot->SetHorizontalAlignment(HAlign_Center);
    ClearSlot->SetVerticalAlignment(VAlign_Center);
    ClearSlot->SetPadding(FMargin(12.f, 0.f));
    RefreshGroupSelection();

    const FText LabelText = LOCTEXT("GroupLabel", "LIGHT GROUP");
    TSharedRef<SWidget> GroupLabel = SNew(STextBlock)
        .Font(GroupDropdown->GetFont())
        .Text(LabelText)
        .Justification(ETextJustify::Center);
    if (const UFGInteractWidget* Window = GetTypedOuter<UFGInteractWidget>())
    {
        const UUserWidget* ColorLabel = Cast<UUserWidget>(Window->GetWidgetFromName(TEXT("mColorLabel")));
        const FTextProperty* Text = ColorLabel
            ? FindFProperty<FTextProperty>(ColorLabel->GetClass(), TEXT("mLabelText")) : nullptr;
        if (Text)
        {
            GroupLabelWidget = CreateWidget<UUserWidget>(this, ColorLabel->GetClass());
            if (GroupLabelWidget)
            {
                Text->SetPropertyValue_InContainer(GroupLabelWidget, LabelText);
                GroupLabelWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
                GroupLabel = GroupLabelWidget->TakeWidget();
            }
        }
    }

    const TSharedRef<SWidget> Contents = SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()
        [
            SNew(SBox).HeightOverride(FixtureDropdownHeight)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1.f)
                [GroupDropdown->TakeWidget()]
                + SHorizontalBox::Slot().AutoWidth().Padding(6.f, 0.f, 0.f, 0.f)
                [ClearGroupButton->TakeWidget()]
            ]
        ]
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
        [SNew(SBox).WidthOverride(100.f).HeightOverride(40.f)[GroupLabel]];

    return SNew(SBox).WidthOverride(FixturePanelWidth)[Contents];
}

void ULightGroupsProbeWidget::NativeConstruct()
{
    Super::NativeConstruct();
    if (!GetWorld() || GetWorld()->GetNetMode() == NM_DedicatedServer || !Cast<AFGBuildableLightSource>(GetTarget()))
    {
        SetVisibility(ESlateVisibility::Collapsed);
        return;
    }
    SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    UE_LOG(LogLightGroupsProbe, Display, TEXT("Configure widget %s constructed for %s"), *GetName(), *GetNameSafe(GetTarget()));
    LightChangedHandle = LightGroupsProbe::OnLightChanged.AddUObject(this, &ULightGroupsProbeWidget::RefreshLightState);
    if (GetWorld()->GetNetMode() == NM_Client)
    {
        RemoteStateHandle = ALightGroupsProbeState::OnRemoteStateChanged.AddUObject(this, &ULightGroupsProbeWidget::RefreshRemoteState);
    }
    QueuePreviewUpdate();
    ManagerSetupAttempts = 0;
    ManagerSetupHandle = GetWorld()->GetTimerManager().SetTimerForNextTick(this, &ULightGroupsProbeWidget::InstallManagerTab);
    if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Slot))
    {
        const UFGInteractWidget* Window = GetTypedOuter<UFGInteractWidget>();
        const UWidget* Clipboard = Window ? Window->GetWidgetFromName(TEXT("mCopyPasteButtons")) : nullptr;
        const UCanvasPanelSlot* ClipboardSlot = Clipboard ? Cast<UCanvasPanelSlot>(Clipboard->Slot) : nullptr;
        if (ClipboardSlot)
        {
            CanvasSlot->SetAnchors(ClipboardSlot->GetAnchors());
            CanvasSlot->SetAlignment(FVector2D::ZeroVector);
            CanvasSlot->SetPosition(ClipboardSlot->GetPosition() + FVector2D(ClipboardSlot->GetSize().X + 12., 2.));
        }
        else
        {
            CanvasSlot->SetAnchors(FAnchors(0.5f, 1.f));
            CanvasSlot->SetAlignment(FVector2D(0.5, 1.));
            CanvasSlot->SetPosition(FVector2D(0., -12.));
        }
        CanvasSlot->SetAutoSize(true);
        CanvasSlot->SetZOrder(10);
    }
}

void ULightGroupsProbeWidget::ReleaseSlateResources(bool bReleaseChildren)
{
    Super::ReleaseSlateResources(bReleaseChildren);
    if (GroupDropdown)
    {
        GroupDropdown->ReleaseSlateResources(bReleaseChildren);
    }
    if (ClearGroupButton)
    {
        ClearGroupButton->ReleaseSlateResources(bReleaseChildren);
    }
    if (GroupLabelWidget)
    {
        GroupLabelWidget->ReleaseSlateResources(bReleaseChildren);
    }
}

void ULightGroupsProbeWidget::InstallManagerTab()
{
    UFGInteractWidget* Window = GetTypedOuter<UFGInteractWidget>();
    UUserWidget* Frame = Window ? Cast<UUserWidget>(Window->GetWidgetFromName(TEXT("Widget_Window_DarkMode"))) : nullptr;
    UUserWidget* TabsWidget = Frame ? Cast<UUserWidget>(Frame->GetWidgetFromName(TEXT("Widget_TabsContainer"))) : nullptr;
    UCanvasPanel* Buttons = TabsWidget ? Cast<UCanvasPanel>(TabsWidget->GetWidgetFromName(TEXT("mContainer"))) : nullptr;
    UNamedSlot* Body = Frame ? Cast<UNamedSlot>(Frame->GetWidgetFromName(TEXT("WindowBody"))) : nullptr;
    UHorizontalBox* Row = Body ? Cast<UHorizontalBox>(Body->GetParent()) : nullptr;
    const FArrayProperty* Tabs = Frame ? FindFProperty<FArrayProperty>(Frame->GetClass(), TEXT("mTabs")) : nullptr;
    const FArrayProperty* ContainerTabs = TabsWidget ? FindFProperty<FArrayProperty>(TabsWidget->GetClass(), TEXT("mButtons")) : nullptr;
    const FStructProperty* TabEntry = Tabs ? CastField<FStructProperty>(Tabs->Inner) : nullptr;
    if (!Tabs || !ContainerTabs || !TabEntry || !Row || !Buttons || !Tabs->Inner->SameType(ContainerTabs->Inner))
    {
        UE_LOG(LogLightGroupsProbe, Warning, TEXT("Light Groups manager could not resolve the fixture window tabs"));
        return;
    }
    void* TabData = Tabs->ContainerPtrToValuePtr<void>(Frame);
    FScriptArrayHelper Entries(Tabs, TabData);
    if (Entries.Num() == 0 || Buttons->GetChildrenCount() == 0)
    {
        if (++ManagerSetupAttempts < 10)
        {
            ManagerSetupHandle = GetWorld()->GetTimerManager().SetTimerForNextTick(this, &ULightGroupsProbeWidget::InstallManagerTab);
        }
        return;
    }
    const FTextProperty* Title = nullptr;
    for (TFieldIterator<FTextProperty> Field(TabEntry->Struct); Field; ++Field)
    {
        Title = *Field;
        break;
    }
    UFunction* Generate = TabsWidget->FindFunction(TEXT("GenerateButtons"));
    if (!Title || !Generate || Generate->ParmsSize != 0)
    {
        return;
    }
    ManagerWidget = CreateWidget<ULightGroupsManagerWidget>(this, ULightGroupsManagerWidget::StaticClass());
    if (!ManagerWidget)
    {
        return;
    }

    const FText ManagerTitle = LOCTEXT("ManagerTab", "Light Groups");
    ManagerTabIndex = Entries.AddValue();
    TabEntry->Struct->CopyScriptStruct(Entries.GetRawPtr(ManagerTabIndex), Entries.GetRawPtr(0));
    Title->SetPropertyValue_InContainer(Entries.GetRawPtr(ManagerTabIndex), ManagerTitle);
    ContainerTabs->CopyCompleteValue(ContainerTabs->ContainerPtrToValuePtr<void>(TabsWidget), TabData);
    TabsWidget->ProcessEvent(Generate, nullptr);
    UUserWidget* FixtureTab = Cast<UUserWidget>(Buttons->GetChildAt(0));
    UUserWidget* ManagerTab = Cast<UUserWidget>(Buttons->GetChildAt(ManagerTabIndex));
    UButton* FixtureButton = FixtureTab ? Cast<UButton>(FixtureTab->GetWidgetFromName(TEXT("mButton"))) : nullptr;
    UButton* ManagerButton = ManagerTab ? Cast<UButton>(ManagerTab->GetWidgetFromName(TEXT("mButton"))) : nullptr;
    if (!FixtureButton || !ManagerButton)
    {
        Entries.RemoveValues(ManagerTabIndex, 1);
        ContainerTabs->CopyCompleteValue(ContainerTabs->ContainerPtrToValuePtr<void>(TabsWidget), TabData);
        TabsWidget->ProcessEvent(Generate, nullptr);
        ManagerWidget = nullptr;
        ManagerTabIndex = INDEX_NONE;
        UE_LOG(LogLightGroupsProbe, Warning, TEXT("Light Groups manager could not bind the fixture tabs"));
        return;
    }
    if (UFunction* SetTitle = ManagerTab->FindFunction(TEXT("SetTitle")))
    {
        FStructOnScope Arguments(SetTitle);
        for (TFieldIterator<FTextProperty> Field(SetTitle); Field; ++Field)
        {
            if (Field->HasAnyPropertyFlags(CPF_Parm) && !Field->HasAnyPropertyFlags(CPF_OutParm))
            {
                Field->SetPropertyValue_InContainer(Arguments.GetStructMemory(), ManagerTitle);
                ManagerTab->ProcessEvent(SetTitle, Arguments.GetStructMemory());
                break;
            }
        }
    }

    FVector2D ButtonSize(190., 42.);
    const FStructProperty* NativeSize = FindFProperty<FStructProperty>(TabsWidget->GetClass(), TEXT("mButtonSize"));
    if (NativeSize && NativeSize->Struct == TBaseStructure<FVector2D>::Get())
    {
        const FVector2D Size = *NativeSize->ContainerPtrToValuePtr<FVector2D>(TabsWidget);
        if (Size.X > 0. && Size.Y > 0.)
        {
            ButtonSize = Size;
        }
    }
    for (int32 Index = 0; Index < Buttons->GetChildrenCount(); ++Index)
    {
        if (UCanvasPanelSlot* ButtonSlot = Cast<UCanvasPanelSlot>(Buttons->GetChildAt(Index)->Slot))
        {
            ButtonSlot->SetAnchors(FAnchors(0.f, 0.f));
            ButtonSlot->SetAlignment(FVector2D::ZeroVector);
            ButtonSlot->SetAutoSize(false);
            ButtonSlot->SetPosition(FVector2D(ButtonSize.X * Index, 0.));
            ButtonSlot->SetSize(ButtonSize);
        }
    }
    WindowFrame = Frame;
    FixtureBody = Body;
    FixtureBodyVisibility = Body->GetVisibility();
    ManagerWidget->SetHost(this);
    FixtureTabBackground = AddTabBackground(*FixtureButton);
    ManagerTabBackground = AddTabBackground(*ManagerButton);
    FixtureButton->OnClicked.AddUniqueDynamic(this, &ULightGroupsProbeWidget::OpenFixtureTab);
    ManagerButton->OnClicked.AddUniqueDynamic(this, &ULightGroupsProbeWidget::OpenManagerTab);
    UCanvasPanel* Header = Cast<UCanvasPanel>(TabsWidget->GetParent());
    const UCanvasPanelSlot* TabsSlot = Cast<UCanvasPanelSlot>(TabsWidget->Slot);
    if (Header && TabsSlot)
    {
        // The native tab style can disable its own selected button. Keep the header hit areas independent.
        UCanvasPanel* HitAreas = NewObject<UCanvasPanel>(Header);
        HitAreas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        UCanvasPanelSlot* InputSlot = Header->AddChildToCanvas(HitAreas);
        InputSlot->SetLayout(TabsSlot->GetLayout());
        InputSlot->SetAutoSize(TabsSlot->GetAutoSize());
        InputSlot->SetZOrder(TabsSlot->GetZOrder() + 1);
        for (int32 Index : {0, ManagerTabIndex})
        {
            ULightGroupsDraftButton* Input = NewObject<ULightGroupsDraftButton>(HitAreas);
            Input->BindTab(*this, Index == ManagerTabIndex);
            UCanvasPanelSlot* ButtonSlot = HitAreas->AddChildToCanvas(Input);
            ButtonSlot->SetPosition(FVector2D(ButtonSize.X * Index, 0.));
            ButtonSlot->SetSize(ButtonSize);
        }
        TabInputs.Add(HitAreas);
    }
    OpenFixtureTab();
    UE_LOG(LogLightGroupsProbe, Display, TEXT("Installed Light Groups manager tab (%d native buttons)"), Buttons->GetChildrenCount());
}

void ULightGroupsProbeWidget::OpenManagerTab()
{
    SelectTab(ManagerTabIndex);
}

void ULightGroupsProbeWidget::OpenFixtureTab()
{
    if (bManagerOpen)
    {
        UE_LOG(LogLightGroupsProbe, Display, TEXT("Light Groups returning to fixture Configure"));
    }
    SelectTab(0);
}

void ULightGroupsProbeWidget::SelectTab(int32 Index)
{
    UWidget* Body = FixtureBody.Get();
    if (!Body || !ManagerWidget)
    {
        return;
    }
    const bool bManage = Index == ManagerTabIndex;
    if (bManage && !bManagerOpen)
    {
        EnterManager();
    }
    else if (!bManage && bManagerOpen)
    {
        LeaveManager();
        RefreshGroupSelection();
        QueuePreviewUpdate();
    }

    UUserWidget* Frame = WindowFrame.Get();
    UUserWidget* Tabs = Frame ? Cast<UUserWidget>(Frame->GetWidgetFromName(TEXT("Widget_TabsContainer"))) : nullptr;
    UCanvasPanel* Buttons = Tabs ? Cast<UCanvasPanel>(Tabs->GetWidgetFromName(TEXT("mContainer"))) : nullptr;
    const int32 ActiveIndex = bManagerOpen ? ManagerTabIndex : 0;
    UWidget* Active = Buttons ? Buttons->GetChildAt(ActiveIndex) : nullptr;
    if (UFunction* SetActive = Active ? Tabs->FindFunction(TEXT("SetActiveButton")) : nullptr)
    {
        FStructOnScope Arguments(SetActive);
        for (TFieldIterator<FObjectPropertyBase> Field(SetActive); Field; ++Field)
        {
            if (Field->HasAnyPropertyFlags(CPF_Parm) && !Field->HasAnyPropertyFlags(CPF_OutParm)
                && Active->IsA(Field->PropertyClass))
            {
                Field->SetObjectPropertyValue_InContainer(Arguments.GetStructMemory(), Active);
                Tabs->ProcessEvent(SetActive, Arguments.GetStructMemory());
                break;
            }
        }
    }
    if (UImage* Background = FixtureTabBackground.Get())
    {
        Background->SetColorAndOpacity(bManagerOpen ? UnselectedTabGray : SelectedTabGray);
    }
    if (UImage* Background = ManagerTabBackground.Get())
    {
        Background->SetColorAndOpacity(bManagerOpen ? SelectedTabGray : UnselectedTabGray);
    }
    UE_LOG(LogLightGroupsProbe, Display, TEXT("Configure active tab: %s (fixture background=%d, manager background=%d)"),
        bManagerOpen ? TEXT("Light Groups") : TEXT("fixture"), FixtureTabBackground.IsValid(), ManagerTabBackground.IsValid());
}

void ULightGroupsProbeWidget::EnterManager()
{
    UNamedSlot* Body = FixtureBody.Get();
    UFGInteractWidget* FixtureWindow = GetTypedOuter<UFGInteractWidget>();
    AFGBuildableSubsystem* Buildables = AFGBuildableSubsystem::Get(GetWorld());
    const TSharedPtr<SWidget> BodySlate = Body ? Body->GetCachedWidget() : nullptr;
    if (!BodySlate || !FixtureWindow || !ManagerWidget || !Buildables)
    {
        return;
    }

    // Instantiate the stock Blueprint without a fixture target. Display only its configuration body.
    UFGInteractWidget* Window = CreateWidget<UFGInteractWidget>(this, FixtureWindow->GetClass());
    UUserWidget* DraftFrame = Window ? Cast<UUserWidget>(Window->GetWidgetFromName(TEXT("Widget_Window_DarkMode"))) : nullptr;
    UNamedSlot* DraftBody = DraftFrame ? Cast<UNamedSlot>(DraftFrame->GetWidgetFromName(TEXT("WindowBody"))) : nullptr;
    UCanvasPanel* Canvas = DraftBody ? Cast<UCanvasPanel>(DraftBody->GetContent()) : nullptr;
    USlider* Slider = Window ? Cast<USlider>(Window->GetWidgetFromName(TEXT("mIntensitySlider"))) : nullptr;
    if (!Canvas || !Slider)
    {
        UE_LOG(LogLightGroupsProbe, Warning, TEXT("Light Groups could not instantiate the stock configuration body"));
        return;
    }

    DraftWindow = Window;
    NativeCanvas = Canvas;
    DraftSlider = Slider;
    DraftIntensityField = Cast<UEditableText>(Window->GetWidgetFromName(IntensityField));
    DraftPreviewIntensity = Cast<UTextBlock>(Window->GetWidgetFromName(TEXT("mSelectedIntensity")));
    DraftPreviewSwatch = Cast<UImage>(Window->GetWidgetFromName(TEXT("mSelectedColor")));
    DraftOrb = Cast<UImage>(Window->GetWidgetFromName(TEXT("mPreview")));
    bLoggedDraftDisplay = false;
    bManagerOpen = true;

    Slider->SetIsEnabled(true);
    Slider->SetVisibility(ESlateVisibility::Visible);
    Slider->OnValueChanged.Clear();
    Slider->OnValueChanged.AddUniqueDynamic(this, &ULightGroupsProbeWidget::OnDraftIntensityChanged);
    if (UEditableText* Intensity = DraftIntensityField.Get())
    {
        Intensity->OnTextCommitted.Clear();
        Intensity->OnTextCommitted.AddUniqueDynamic(this, &ULightGroupsProbeWidget::OnDraftIntensityCommitted);
    }
    for (FName Name : {FName(TEXT("LightGroupsProbe")), FName(TEXT("mCopyPasteButtons")),
        FName(TEXT("Widget_Manufacturing_Warning")), FName(TEXT("GamepadHighlightsAndPrompts"))})
    {
        if (UWidget* Widget = Window->GetWidgetFromName(Name))
        {
            Widget->SetVisibility(ESlateVisibility::Collapsed);
        }
    }

    const auto BindDraftControl = [this](UWidget* Control, FName Event, TFunction<void()> Action)
    {
        ULightGroupsDraftInput* Input = NewObject<ULightGroupsDraftInput>(this);
        if (Control && Input->Bind(*Control, Event, [this, Action = MoveTemp(Action)]
            {
                if (bManagerOpen && ManagerWidget && ManagerWidget->GetDraft() && !bRefreshingVanillaControls)
                {
                    Action();
                }
            }))
        {
            DraftInputs.Add(Input);
        }
        else
        {
            UE_LOG(LogLightGroupsProbe, Warning, TEXT("Could not bind stock group editor input %s.%s"),
                *GetNameSafe(Control), *Event.ToString());
        }
    };
    for (int32 Index = 0; Index < 7; ++Index)
    {
        BindDraftControl(Window->GetWidgetFromName(FName(*FString::Printf(TEXT("mColor_%d"), Index))),
            TEXT("OnClicked"), [this, Index] { ManagerWidget->SelectPreset(Index); });
        UUserWidget* Swatch = FindSwatch(*Window, Index);
        if (Swatch)
        {
            BindDraftControl(Swatch->GetWidgetFromName(TEXT("Button_1")), TEXT("OnClicked"),
                [this, Window, Index]
                {
                    if (const FLinearColor* Color = FindPaletteColor(*Window, Index))
                    {
                        ManagerWidget->OpenPresetEditor(Index, *Color);
                    }
                });
        }
    }
    BindDraftControl(Window->GetWidgetFromName(TEXT("mNightOnlyMode")), TEXT("OnClicked"),
        [this] { ManagerWidget->ToggleNightMode(); });
    UUserWidget* Standby = Cast<UUserWidget>(Window->GetWidgetFromName(TEXT("mStandbyButton")));
    BindDraftControl(Standby ? Standby->GetWidgetFromName(TEXT("mStandbyButton")) : nullptr,
        TEXT("OnClicked"), [this] { ManagerWidget->ToggleStandby(); });

    UNativeWidgetHost* Footer = NewObject<UNativeWidgetHost>(Canvas);
    Footer->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    UCanvasPanelSlot* FooterSlot = Canvas->AddChildToCanvas(Footer);
    if (const UCanvasPanelSlot* SelectorSlot = Cast<UCanvasPanelSlot>(Slot))
    {
        FooterSlot->SetLayout(SelectorSlot->GetLayout());
    }
    FooterSlot->SetAutoSize(true);
    FooterSlot->SetZOrder(40);
    const FSlateFontInfo ActionFont = FindClipboardLabelFont(*FixtureWindow, GroupDropdown->GetFont());
    Footer->SetContent(SNew(SBox).WidthOverride(FixturePanelWidth)
        [ManagerWidget->BuildFooter(FooterScale, FixtureDropdownHeight, GroupDropdown->GetFont(), ActionFont)]);

    StaticCastSharedPtr<SBox>(BodySlate)->SetContent(
        SNew(SBox).WidthOverride(LightBodyWidth).HeightOverride(LightBodyHeight)
        [
            SNew(SBorder).BorderImage(&ManagerSurface).Padding(ManagerInset)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, ManagerColumnGap, 0.f)
                [ManagerWidget->TakeWidget()]
                + SHorizontalBox::Slot().FillWidth(1.f)
                [
                    SNew(SScaleBox).Stretch(EStretch::ScaleToFit)
                    [SNew(SBox).WidthOverride(LightBodyWidth).HeightOverride(LightBodyHeight)[Canvas->TakeWidget()]]
                ]
            ]
        ]);

    Buildables->mOnBuildableLightColorSlotsUpdated.AddUniqueDynamic(this, &ULightGroupsProbeWidget::OnDraftPaletteChanged);
    OnDraftPaletteChanged();
    UE_LOG(LogLightGroupsProbe, Display, TEXT("Created separate stock group editor %s with %d draft inputs"),
        *Window->GetName(), DraftInputs.Num());
}

void ULightGroupsProbeWidget::OnDraftPaletteChanged()
{
    UFGInteractWidget* Window = DraftWindow;
    AFGBuildableSubsystem* Buildables = AFGBuildableSubsystem::Get(GetWorld());
    const FArrayProperty* Colors = Window ? FindFProperty<FArrayProperty>(Window->GetClass(), TEXT("mColorArray")) : nullptr;
    const FStructProperty* Entry = Colors ? CastField<FStructProperty>(Colors->Inner) : nullptr;
    if (!Buildables || !Entry || Entry->Struct != TBaseStructure<FLinearColor>::Get())
    {
        return;
    }
    const TArray<FLinearColor> SharedColors = Buildables->GetBuildableLightColorSlots();
    FScriptArrayHelper Palette(Colors, Colors->ContainerPtrToValuePtr<void>(Window));
    Palette.Resize(SharedColors.Num());
    for (int32 Index = 0; Index < SharedColors.Num(); ++Index)
    {
        *reinterpret_cast<FLinearColor*>(Palette.GetRawPtr(Index)) = SharedColors[Index];
        SetSwatchColor(*Window, Index, SharedColors[Index]);
    }
    RefreshManagerDraft();
}

void ULightGroupsProbeWidget::LeaveManager()
{
    if (!bManagerOpen)
    {
        return;
    }
    bManagerOpen = false;
    if (AFGBuildableSubsystem* Buildables = AFGBuildableSubsystem::Get(GetWorld()))
    {
        Buildables->mOnBuildableLightColorSlotsUpdated.RemoveDynamic(this, &ULightGroupsProbeWidget::OnDraftPaletteChanged);
    }
    ManagerWidget->CancelEdit();
    if (UNamedSlot* Body = FixtureBody.Get())
    {
        const TSharedPtr<SWidget> BodySlate = Body->GetCachedWidget();
        if (BodySlate && Body->GetContent())
        {
            StaticCastSharedPtr<SBox>(BodySlate)->SetContent(Body->GetContent()->TakeWidget());
        }
    }
    DraftInputs.Reset();
    DraftWindow = nullptr;
    NativeCanvas.Reset();
}

void ULightGroupsProbeWidget::OnDraftIntensityChanged(float Value)
{
    if (bManagerOpen && ManagerWidget && ManagerWidget->GetDraft() && !bRefreshingVanillaControls)
    {
        ManagerWidget->SetIntensity(FMath::Lerp(FLightGroupsSavedGroup::MinIntensity, FLightGroupsSavedGroup::MaxIntensity, Value));
    }
}

void ULightGroupsProbeWidget::OnDraftIntensityCommitted(const FText& Text, ETextCommit::Type Method)
{
    if (!bManagerOpen || bRefreshingVanillaControls || !ManagerWidget || !ManagerWidget->GetDraft())
    {
        return;
    }
    if (Text.EqualTo(DraftIntensityPercentage))
    {
        return;
    }
    FString Percent = Text.ToString().TrimStartAndEnd();
    Percent.RemoveFromEnd(TEXT("%"));
    float Value = 0.f;
    if (Method != ETextCommit::OnCleared && FDefaultValueHelper::ParseFloat(Percent, Value) && FMath::IsFinite(Value))
    {
        ManagerWidget->SetIntensity(Value / 100.f);
    }
    else
    {
        RefreshManagerDraft();
    }
}

void ULightGroupsProbeWidget::RefreshManagerDraft()
{
    UCanvasPanel* Canvas = NativeCanvas.Get();
    const FLightGroupsSavedGroup* Draft = ManagerWidget ? ManagerWidget->GetDraft() : nullptr;
    if (!bManagerOpen || !Canvas)
    {
        return;
    }
    Canvas->SetVisibility(Draft ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Hidden);
    Canvas->SetIsEnabled(ManagerWidget && ManagerWidget->CanEditGroups());
    if (UFGInteractWidget* Window = Draft ? DraftWindow.Get() : nullptr)
    {
        FLightSourceControlData Data;
        Data.Intensity = Draft->Intensity;
        Data.IsTimeOfDayAware = Draft->bNightOnly;
        Data.ColorSlotIndex = FMath::Max(0, Draft->Preset);
        TGuardValue<bool> Refreshing(bRefreshingVanillaControls, true);
        RefreshSettings(*Window, Data, true);
        RenderPreviewColor(Window, Data.ColorSlotIndex);
        RefreshPresetSelection(*Window, Data.ColorSlotIndex);
        RefreshStandby(*Window, !Draft->bEnabled);

        DraftIntensityPercentage = FormatIntensity(Data.Intensity);
        SyncDraftPresentation();
    }
}

void ULightGroupsProbeWidget::SyncDraftPresentation()
{
    const FLightGroupsSavedGroup* Draft = bManagerOpen && ManagerWidget ? ManagerWidget->GetDraft() : nullptr;
    UFGInteractWidget* Window = Draft ? DraftWindow.Get() : nullptr;
    if (!Window)
    {
        return;
    }

    TGuardValue<bool> Refreshing(bRefreshingVanillaControls, true);
    USlider* Slider = DraftSlider.Get();
    UEditableText* Intensity = DraftIntensityField.Get();
    UTextBlock* PreviewText = DraftPreviewIntensity.Get();
    const float LeverPosition = ToLeverPosition(Draft->Intensity);
    if (Slider && !FMath::IsNearlyEqual(Slider->GetValue(), LeverPosition))
    {
        Slider->SetValue(LeverPosition);
    }
    if (Intensity && !Intensity->HasKeyboardFocus() && !Intensity->GetText().EqualTo(DraftIntensityPercentage))
    {
        Intensity->SetText(DraftIntensityPercentage);
    }
    if (PreviewText && !PreviewText->GetText().EqualTo(DraftIntensityPercentage))
    {
        PreviewText->SetText(DraftIntensityPercentage);
    }
    const FLinearColor* Color = FindPaletteColor(*Window, FMath::Max(0, Draft->Preset));
    if (Color)
    {
        if (UImage* Swatch = DraftPreviewSwatch.Get(); Swatch && !Swatch->GetColorAndOpacity().Equals(*Color))
        {
            Swatch->SetColorAndOpacity(*Color);
        }
        if (UImage* Orb = DraftOrb.Get())
        {
            SetPreviewOrbIntensity(*Orb, *Color, Draft->Intensity);
        }
    }
    if (!bLoggedDraftDisplay)
    {
        bLoggedDraftDisplay = true;
        FWidgetPath LeverPath;
        const TSharedPtr<SWidget> Lever = Slider ? Slider->GetCachedWidget() : nullptr;
        const bool bLeverMounted = Lever && FSlateApplication::Get().GeneratePathToWidgetUnchecked(
            Lever.ToSharedRef(), LeverPath);
        UE_LOG(LogLightGroupsProbe, Display, TEXT("Draft group display: stored=%.3f lever=%.3f field=%s preview=%s lever-mounted=%d"),
            Draft->Intensity, Slider ? Slider->GetValue() : -1.f, Intensity ? *Intensity->GetText().ToString() : TEXT("<missing>"),
            PreviewText ? *PreviewText->GetText().ToString() : TEXT("<missing>"), bLeverMounted);
    }
}

void ULightGroupsProbeWidget::RemoveManagerTab()
{
    LeaveManager();
    for (const auto& Entry : TabInputs)
    {
        if (UWidget* Input = Entry.Get())
        {
            Input->RemoveFromParent();
        }
    }
    TabInputs.Reset();
    if (UWidget* Body = FixtureBody.Get())
    {
        Body->SetVisibility(FixtureBodyVisibility);
    }
    if (UUserWidget* Frame = WindowFrame.Get())
    {
        if (const FArrayProperty* Tabs = FindFProperty<FArrayProperty>(Frame->GetClass(), TEXT("mTabs")))
        {
            FScriptArrayHelper Entries(Tabs, Tabs->ContainerPtrToValuePtr<void>(Frame));
            if (Entries.IsValidIndex(ManagerTabIndex))
            {
                Entries.RemoveValues(ManagerTabIndex, 1);
            }
        }
    }
    if (ManagerWidget)
    {
        ManagerWidget->RemoveFromParent();
        ManagerWidget = nullptr;
    }
    ManagerTabIndex = INDEX_NONE;
    FixtureTabBackground.Reset();
    ManagerTabBackground.Reset();
    WindowFrame.Reset();
    FixtureBody.Reset();
}

void ULightGroupsProbeWidget::NativeDestruct()
{
    if (!LightChangedHandle.IsValid())
    {
        Super::NativeDestruct();
        return;
    }
    RemoveManagerTab();
    LightGroupsProbe::OnLightChanged.Remove(LightChangedHandle);
    LightChangedHandle.Reset();
    ALightGroupsProbeState::OnRemoteStateChanged.Remove(RemoteStateHandle);
    RemoteStateHandle.Reset();
    ReleaseFixtureEditLock();
    if (UTextBlock* Message = GroupControlMessage.Get())
    {
        Message->RemoveFromParent();
        GroupControlMessage.Reset();
    }
    if (UWorld* World = GetWorld())
    {
        if (World->GetNetMode() == NM_Standalone)
        {
            UE_LOG(LogLightGroupsProbe, Display, TEXT("Configure widget %s destructed for %s"), *GetName(), *GetNameSafe(GetTarget()));
        }
        World->GetTimerManager().ClearTimer(PreviewUpdateHandle);
        World->GetTimerManager().ClearTimer(ManagerSetupHandle);
    }
    Super::NativeDestruct();
}

void ULightGroupsProbeWidget::RefreshLightState(const AFGBuildableLightSource& Light)
{
    if (!bRefreshingVanillaControls && GetTarget() == &Light)
    {
        QueuePreviewUpdate();
    }
}

void ULightGroupsProbeWidget::RefreshRemoteState(UWorld& World)
{
    if (&World == GetWorld())
    {
        if (ManagerWidget)
        {
            ManagerWidget->RefreshGroups();
        }
        QueuePreviewUpdate();
    }
}

void ULightGroupsProbeWidget::QueuePreviewUpdate()
{
    if (UWorld* World = GetWorld(); World && !PreviewUpdateHandle.IsValid())
    {
        // The vanilla Blueprint may repaint the preview after a native setter returns.
        PreviewUpdateHandle = World->GetTimerManager().SetTimerForNextTick(this, &ULightGroupsProbeWidget::UpdateVanillaPreview);
    }
}

void ULightGroupsProbeWidget::ReleaseFixtureEditLock()
{
    for (const TWeakObjectPtr<UWidget>& Control : DisabledEditingControls)
    {
        if (UWidget* Widget = Control.Get())
        {
            Widget->SetIsEnabled(true);
        }
    }
    DisabledEditingControls.Reset();
    if (UTextBlock* Message = GroupControlMessage.Get())
    {
        Message->SetVisibility(ESlateVisibility::Collapsed);
    }
}

bool ULightGroupsProbeWidget::UpdateFixtureEditLock(UFGInteractWidget& Window, AFGBuildableLightSource& Light)
{
    UWorld* World = GetWorld();
    ALightGroupsProbeCommand* Probe = World ? ALightGroupsProbeCommand::Find(*World) : nullptr;
    FText Group = Probe ? Probe->GetControllingGroupName(Light) : FText::GetEmpty();
    if (World && World->GetNetMode() == NM_Client)
    {
        if (ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*World); State && State->HasRemoteState())
        {
            const FLightGroupsSavedMembership Member = State->GetFixtureMembership(Light);
            if (Member.bGroupApplied)
            {
                if (const FLightGroupsSavedGroup* Settings = State->GetGroups().Find(Member.GroupId))
                {
                    Group = FText::FromString(Settings->Name);
                }
            }
        }
    }
    if (Group.IsEmpty())
    {
        ReleaseFixtureEditLock();
        return false;
    }

    const auto DisableControl = [this](UWidget* Control)
    {
        if (Control && Control->GetIsEnabled())
        {
            DisabledEditingControls.AddUnique(Control);
            Control->SetIsEnabled(false);
        }
    };
    static const FName Controls[] = {IntensityField, TEXT("mIntensitySlider"), TEXT("mNightOnlyMode"), TEXT("mStandbyButton"),
        TEXT("mColorSelector"), TEXT("mColorPreviewManager"), TEXT("mColor_0"), TEXT("mColor_1"),
        TEXT("mColor_2"), TEXT("mColor_3"), TEXT("mColor_4"), TEXT("mColor_5"), TEXT("mColor_6"),
        TEXT("ColorPreview_0"), TEXT("ColorPreview_1"), TEXT("ColorPreview_2"), TEXT("ColorPreview_3"),
        TEXT("ColorPreview_4"), TEXT("ColorPreview_5"), TEXT("ColorPreview_6")};
    for (FName Name : Controls)
    {
        DisableControl(Window.GetWidgetFromName(Name));
    }
    if (UUserWidget* Clipboard = Cast<UUserWidget>(Window.GetWidgetFromName(TEXT("mCopyPasteButtons"))))
    {
        DisableControl(Clipboard->GetWidgetFromName(TEXT("mPasteButton")));
    }

    UTextBlock* Message = GroupControlMessage.Get();
    if (!Message)
    {
        UWidget* FirstPreset = Window.GetWidgetFromName(TEXT("ColorPreview_0"));
        UCanvasPanel* Canvas = FirstPreset ? Cast<UCanvasPanel>(FirstPreset->GetParent()) : nullptr;
        UCanvasPanelSlot* PresetSlot = FirstPreset ? Cast<UCanvasPanelSlot>(FirstPreset->Slot) : nullptr;
        if (!Canvas || !PresetSlot)
        {
            return true;
        }

        Message = NewObject<UTextBlock>(this);
        Message->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 16));
        Message->SetColorAndOpacity(FSlateColor(SatisfactoryOrange));
        Message->SetShadowOffset(FVector2D(1., 1.));
        Message->SetShadowColorAndOpacity(FLinearColor::Black);
        UCanvasPanelSlot* MessageSlot = Canvas->AddChildToCanvas(Message);
        MessageSlot->SetAnchors(PresetSlot->GetAnchors());
        const UWidget* LastPreset = Window.GetWidgetFromName(TEXT("ColorPreview_6"));
        const UCanvasPanelSlot* LastSlot = LastPreset ? Cast<UCanvasPanelSlot>(LastPreset->Slot) : nullptr;
        const FVector2D FirstPosition = PresetSlot->GetPosition();
        FVector2D Position = FirstPosition + PresetSlot->GetSize() * 0.5;
        if (LastSlot && LastPreset->GetParent() == Canvas)
        {
            Position.X = (FirstPosition.X + LastSlot->GetPosition().X + LastSlot->GetSize().X) * 0.5;
        }
        MessageSlot->SetAlignment(FVector2D(0.5, 0.5));
        MessageSlot->SetPosition(Position);
        MessageSlot->SetAutoSize(true);
        MessageSlot->SetZOrder(10);
        GroupControlMessage = Message;
    }

    Message->SetText(FText::Format(LOCTEXT("GroupControlMessage", "Controlled by {0}"), Group));
    Message->SetVisibility(ESlateVisibility::HitTestInvisible);
    return true;
}

void ULightGroupsProbeWidget::UpdateVanillaPreview()
{
    PreviewUpdateHandle.Invalidate();
    if (bManagerOpen)
    {
        RefreshManagerDraft();
        return;
    }
    UFGInteractWidget* Window = GetTypedOuter<UFGInteractWidget>();
    AFGBuildableLightSource* Light = Window ? Cast<AFGBuildableLightSource>(Window->mInteractObject) : nullptr;
    if (!IsValid(Light))
    {
        ReleaseFixtureEditLock();
        return;
    }

    const bool bWasGroupControlled = !DisabledEditingControls.IsEmpty();
    const bool bGroupControlled = UpdateFixtureEditLock(*Window, *Light);
    RefreshGroupSelection();
    const FLightSourceControlData Actual = Light->GetLightControlData();
    const int32 SlotIndex = Actual.ColorSlotIndex;
    TGuardValue<bool> Refreshing(bRefreshingVanillaControls, true);
    // On open the Blueprint can already have the right control data and still show stale readouts.
    if (!RefreshSettings(*Window, Actual, bGroupControlled || bWasGroupControlled))
    {
        return;
    }
    UE_LOG(LogLightGroupsProbe, Display, TEXT("Configure refresh for %s: intensity=%.3f night-only=%d slot=%d"),
        *Light->GetName(), Actual.Intensity, Actual.IsTimeOfDayAware, SlotIndex);

    RenderPreviewColor(Window, SlotIndex);
    RefreshPresetSelection(*Window, SlotIndex);
    if (bGroupControlled)
    {
        SyncLockedFixtureIntensity(*Window, Actual);
    }
}

void ULightGroupsProbeWidget::RenderPreviewColor(UFGInteractWidget* Window, int32 SlotIndex)
{
    static const FName UpdateColor(TEXT("UpdatePreviewColor"));
    static const FName UpdateMaterial(TEXT("UpdatePreviewMaterial"));
    static const FName IndexName(TEXT("Index"));
    UFunction* PreviewColor = Window->FindFunction(UpdateColor);
    UFunction* PreviewMaterial = Window->FindFunction(UpdateMaterial);
    const FIntProperty* Index = PreviewColor ? FindFProperty<FIntProperty>(PreviewColor, IndexName) : nullptr;
    if (!Index || !Index->HasAnyPropertyFlags(CPF_Parm) || PreviewColor->NumParms != 1
        || !PreviewMaterial || PreviewMaterial->ParmsSize != 0)
    {
        return;
    }

    FStructOnScope ColorArguments(PreviewColor);
    Index->SetPropertyValue_InContainer(ColorArguments.GetStructMemory(), SlotIndex);
    Window->ProcessEvent(PreviewColor, ColorArguments.GetStructMemory());
    Window->ProcessEvent(PreviewMaterial, nullptr);
}

AActor* ULightGroupsProbeWidget::GetTarget() const
{
    const UFGInteractWidget* Window = GetTypedOuter<UFGInteractWidget>();
    return Window ? Cast<AActor>(Window->mInteractObject) : nullptr;
}

void ULightGroupsProbeWidget::RefreshGroupSelection()
{
    if (!GroupDropdown)
    {
        return;
    }
    UWorld* World = GetWorld();
    AFGBuildableLightSource* Light = Cast<AFGBuildableLightSource>(GetTarget());
    ALightGroupsProbeState* State = World && Light ? ALightGroupsProbeState::Find(*World) : nullptr;
    const bool bReady = State && (World->GetNetMode() == NM_Client ? State->HasRemoteState() : State->CanEditSavedState());
    TMap<FString, int32> Options;
    int32 SelectedId = 0;
    FString Selected;
    if (bReady)
    {
        SelectedId = State->GetFixtureMembership(*Light).GroupId;
        for (const auto& Entry : State->GetGroups())
        {
            Options.Add(Entry.Value.Name, Entry.Key);
            if (Entry.Key == SelectedId)
            {
                Selected = Entry.Value.Name;
            }
        }
    }
    TGuardValue<bool> Updating(bRefreshingGroupSelection, true);
    if (!GroupOptions.OrderIndependentCompareEqual(Options))
    {
        GroupOptions = MoveTemp(Options);
        TArray<FString> Names;
        GroupOptions.GetKeys(Names);
        Names.Sort();
        GroupDropdown->ClearOptions();
        for (const FString& Name : Names)
        {
            GroupDropdown->AddOption(Name);
        }
    }
    if (GroupDropdown->GetSelectedOption() != Selected)
    {
        if (Selected.IsEmpty())
        {
            GroupDropdown->ClearSelection();
        }
        else
        {
            GroupDropdown->SetSelectedOption(Selected);
        }
    }
    GroupDropdown->SetIsEnabled(bReady);
    ClearGroupButton->SetIsEnabled(bReady && SelectedId != 0);
}

void ULightGroupsProbeWidget::OnGroupSelected(FString Selection, ESelectInfo::Type SelectionType)
{
    if (bRefreshingGroupSelection || SelectionType == ESelectInfo::Direct || SelectionType == ESelectInfo::OnNavigation)
    {
        return;
    }
    if (const int32* Group = GroupOptions.Find(Selection))
    {
        SetGroupAssignment(*Group);
    }
    else
    {
        RefreshGroupSelection();
    }
}

void ULightGroupsProbeWidget::OnClearGroup()
{
    SetGroupAssignment(0);
}

void ULightGroupsProbeWidget::SetGroupAssignment(int32 GroupId)
{
    UWorld* World = GetWorld();
    AFGBuildableLightSource* Light = Cast<AFGBuildableLightSource>(GetTarget());
    if (World && Light)
    {
        if (World->GetNetMode() != NM_Client)
        {
            if (ALightGroupsProbeCommand* Probe = ALightGroupsProbeCommand::Find(*World))
            {
                Probe->AssignGroup(*Light, GroupId);
            }
        }
        else if (ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*World); State && State->HasRemoteState())
        {
            const UFGInteractWidget* Window = GetTypedOuter<UFGInteractWidget>();
            AFGPlayerController* Player = Cast<AFGPlayerController>(Window ? Window->GetOwningPlayer() : GetOwningPlayer());
            if (ULightGroupsRemoteCallObject* Remote = Player ? Player->GetRemoteCallObjectOfClass<ULightGroupsRemoteCallObject>() : nullptr)
            {
                Remote->Server_AssignGroup(Light, State->GetFixtureMembership(*Light).GroupId, GroupId);
            }
        }
    }
    RefreshGroupSelection();
}

#undef LOCTEXT_NAMESPACE
