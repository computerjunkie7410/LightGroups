#include "LightGroupsProbeWidget.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ComboBoxString.h"
#include "Components/HorizontalBox.h"
#include "Components/Image.h"
#include "Components/NamedSlot.h"
#include "Components/NativeWidgetHost.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "FGBuildableSubsystem.h"
#include "LightGroupsDraftButton.h"
#include "LightGroupsFixtureControls.h"
#include "LightGroupsManagerWidget.h"
#include "LightGroupsRuntimeSubsystem.h"
#include "Misc/DefaultValueHelper.h"
#include "TimerManager.h"
#include "UI/FGInteractWidget.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"

#define LOCTEXT_NAMESPACE "LightGroupsProbe"

namespace FixtureControls = LightGroups::FixtureControls;

namespace
{
    constexpr float LightBodyWidth = 848.f;
    constexpr float LightBodyHeight = 728.f;
    constexpr float ManagerInset = 6.f;
    constexpr float ManagerColumnGap = 6.f;
    constexpr float DraftBodyWidth = LightBodyWidth - 2.f * ManagerInset
        - ULightGroupsManagerWidget::GroupListWidth - ManagerColumnGap;
    constexpr float FooterScale = LightBodyWidth / DraftBodyWidth;
    const FSlateRoundedBoxBrush ManagerSurface(FLinearColor::FromSRGBColor(FColor(57, 57, 57)), 5.f);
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

    UUserWidget* FindFixtureFrame(const UFGInteractWidget* Window)
    {
        return Window ? Cast<UUserWidget>(Window->GetWidgetFromName(TEXT("Widget_Window_DarkMode"))) : nullptr;
    }

    UNamedSlot* FindFixtureBody(const UUserWidget* Frame)
    {
        return Frame ? Cast<UNamedSlot>(Frame->GetWidgetFromName(TEXT("WindowBody"))) : nullptr;
    }

    UUserWidget* FindTabStrip(const UUserWidget* Frame)
    {
        return Frame ? Cast<UUserWidget>(Frame->GetWidgetFromName(TEXT("Widget_TabsContainer"))) : nullptr;
    }

    UCanvasPanel* FindTabButtons(const UUserWidget* TabStrip)
    {
        return TabStrip ? Cast<UCanvasPanel>(TabStrip->GetWidgetFromName(TEXT("mContainer"))) : nullptr;
    }
}

void ULightGroupsProbeWidget::InstallManagerTab()
{
    UFGInteractWidget* Window = GetTypedOuter<UFGInteractWidget>();
    UUserWidget* Frame = FindFixtureFrame(Window);
    UUserWidget* TabsWidget = FindTabStrip(Frame);
    UCanvasPanel* Buttons = FindTabButtons(TabsWidget);
    UNamedSlot* Body = FindFixtureBody(Frame);
    UHorizontalBox* Row = Body ? Cast<UHorizontalBox>(Body->GetParent()) : nullptr;
    const FArrayProperty* Tabs = Frame ? FindFProperty<FArrayProperty>(Frame->GetClass(), TEXT("mTabs")) : nullptr;
    const FArrayProperty* ContainerTabs = TabsWidget ? FindFProperty<FArrayProperty>(TabsWidget->GetClass(), TEXT("mButtons")) : nullptr;
    const FStructProperty* TabEntry = Tabs ? CastField<FStructProperty>(Tabs->Inner) : nullptr;
    if (!Tabs || !ContainerTabs || !TabEntry || !Row || !Buttons || !Tabs->Inner->SameType(ContainerTabs->Inner))
    {
        UE_LOG(LogLightGroups, Warning, TEXT("Light Groups manager could not resolve the fixture window tabs"));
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
        UE_LOG(LogLightGroups, Warning, TEXT("Light Groups manager could not bind the fixture tabs"));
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
            Input->BindAction(*this, Index == ManagerTabIndex
                ? &ULightGroupsProbeWidget::OpenManagerTab : &ULightGroupsProbeWidget::OpenFixtureTab);
            UCanvasPanelSlot* ButtonSlot = HitAreas->AddChildToCanvas(Input);
            ButtonSlot->SetPosition(FVector2D(ButtonSize.X * Index, 0.));
            ButtonSlot->SetSize(ButtonSize);
        }
        TabInputs.Add(HitAreas);
    }
    OpenFixtureTab();
}

void ULightGroupsProbeWidget::OpenManagerTab()
{
    SelectTab(ManagerTabIndex);
}

void ULightGroupsProbeWidget::OpenFixtureTab()
{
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
    UUserWidget* Tabs = FindTabStrip(Frame);
    UCanvasPanel* Buttons = FindTabButtons(Tabs);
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
    UUserWidget* DraftFrame = FindFixtureFrame(Window);
    UNamedSlot* DraftBody = FindFixtureBody(DraftFrame);
    UCanvasPanel* Canvas = DraftBody ? Cast<UCanvasPanel>(DraftBody->GetContent()) : nullptr;
    USlider* Slider = Window ? Cast<USlider>(Window->GetWidgetFromName(TEXT("mIntensitySlider"))) : nullptr;
    if (!Canvas || !Slider)
    {
        UE_LOG(LogLightGroups, Warning, TEXT("Light Groups could not instantiate the stock configuration body"));
        return;
    }

    DraftWindow = Window;
    NativeCanvas = Canvas;
    DraftSlider = Slider;
    DraftIntensityField = Cast<UEditableText>(Window->GetWidgetFromName(FixtureControls::IntensityField));
    DraftPreviewIntensity = Cast<UTextBlock>(Window->GetWidgetFromName(TEXT("mSelectedIntensity")));
    DraftPreviewSwatch = Cast<UImage>(Window->GetWidgetFromName(TEXT("mSelectedColor")));
    DraftOrb = Cast<UImage>(Window->GetWidgetFromName(TEXT("mPreview")));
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
                if (CanChangeDraftControls())
                {
                    Action();
                }
            }))
        {
            DraftInputs.Add(Input);
        }
        else
        {
            UE_LOG(LogLightGroups, Warning, TEXT("Could not bind stock group editor input %s.%s"),
                *GetNameSafe(Control), *Event.ToString());
        }
    };
    for (int32 Index = 0; Index < FixtureControls::PresetCount; ++Index)
    {
        BindDraftControl(FixtureControls::FindPresetToggle(*Window, Index),
            TEXT("OnClicked"), [this, Index] { ManagerWidget->SelectPreset(Index); });
        UUserWidget* Swatch = FixtureControls::FindSwatch(*Window, Index);
        if (Swatch)
        {
            BindDraftControl(Swatch->GetWidgetFromName(TEXT("Button_1")), TEXT("OnClicked"),
                [this, Window, Index]
                {
                    if (const FLinearColor* Color = FixtureControls::FindPaletteColor(*Window, Index))
                    {
                        ManagerWidget->OpenPresetEditor(Index, *Color);
                    }
                });
        }
    }

    const auto BindDraftSwitch = [this, Canvas, Window](FName Name, ULightGroupsDraftButton::FAction Action)
    {
        UWidget* Visual = Window->GetWidgetFromName(Name);
        const UCanvasPanelSlot* SourceSlot = Visual ? Cast<UCanvasPanelSlot>(Visual->Slot) : nullptr;
        if (!SourceSlot || Visual->GetParent() != Canvas)
        {
            UE_LOG(LogLightGroups, Warning, TEXT("Could not find the stock group switch slot for %s"), *Name.ToString());
            return;
        }

        // Keep the stock switch as the button's visual so its desired size drives the same canvas layout.
        const FAnchorData Layout = SourceSlot->GetLayout();
        const bool bAutoSize = SourceSlot->GetAutoSize();
        const int32 ZOrder = SourceSlot->GetZOrder();
        Visual->RemoveFromParent();

        ULightGroupsDraftButton* Input = NewObject<ULightGroupsDraftButton>(Canvas);
        Input->BindAction(*this, Action);
        USizeBox* Display = NewObject<USizeBox>(Input);
        Display->SetVisibility(ESlateVisibility::HitTestInvisible);
        Display->SetContent(Visual);
        UButtonSlot* ContentSlot = CastChecked<UButtonSlot>(Input->SetContent(Display));
        ContentSlot->SetPadding(FMargin(0.f));
        ContentSlot->SetHorizontalAlignment(HAlign_Fill);
        ContentSlot->SetVerticalAlignment(VAlign_Fill);

        UCanvasPanelSlot* InputSlot = Canvas->AddChildToCanvas(Input);
        InputSlot->SetLayout(Layout);
        InputSlot->SetAutoSize(bAutoSize);
        InputSlot->SetZOrder(ZOrder);
    };
    BindDraftSwitch(TEXT("mNightOnlyMode"), &ULightGroupsProbeWidget::OnDraftNightOnlyClicked);
    BindDraftSwitch(TEXT("mStandbyButton"), &ULightGroupsProbeWidget::OnDraftStandbyClicked);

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
}

bool ULightGroupsProbeWidget::CanChangeDraftControls() const
{
    return bManagerOpen && ManagerWidget && ManagerWidget->GetDraft() && !bRefreshingVanillaControls;
}

void ULightGroupsProbeWidget::OnDraftNightOnlyClicked()
{
    if (CanChangeDraftControls())
    {
        ManagerWidget->ToggleNightMode();
        QueuePreviewUpdate();
    }
}

void ULightGroupsProbeWidget::OnDraftStandbyClicked()
{
    if (CanChangeDraftControls())
    {
        ManagerWidget->ToggleStandby();
        QueuePreviewUpdate();
    }
}

void ULightGroupsProbeWidget::OnDraftPaletteChanged()
{
    UFGInteractWidget* Window = DraftWindow;
    AFGBuildableSubsystem* Buildables = AFGBuildableSubsystem::Get(GetWorld());
    if (!Window || !Buildables || !FixtureControls::SetPalette(*Window, Buildables->GetBuildableLightColorSlots()))
    {
        return;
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
        FixtureControls::RefreshSettings(*Window, Data, true);
        FixtureControls::RenderPreviewColor(*Window, Data.ColorSlotIndex);
        FixtureControls::RefreshPresetSelection(*Window, Data.ColorSlotIndex);
        FixtureControls::RefreshStandby(*Window, !Draft->bEnabled);

        DraftIntensityPercentage = FixtureControls::FormatIntensity(Data.Intensity);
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
    const float LeverPosition = FixtureControls::ToLeverPosition(Draft->Intensity);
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
    const FLinearColor* Color = FixtureControls::FindPaletteColor(*Window, FMath::Max(0, Draft->Preset));
    if (Color)
    {
        if (UImage* Swatch = DraftPreviewSwatch.Get(); Swatch && !Swatch->GetColorAndOpacity().Equals(*Color))
        {
            Swatch->SetColorAndOpacity(*Color);
        }
        if (UImage* Orb = DraftOrb.Get())
        {
            FixtureControls::SetPreviewOrbIntensity(*Orb, *Color, Draft->Intensity);
        }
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

#undef LOCTEXT_NAMESPACE
