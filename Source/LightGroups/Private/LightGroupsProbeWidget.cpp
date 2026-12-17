#include "LightGroupsProbeWidget.h"
#include "FGBuildableSubsystem.h"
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
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "LightGroupsRuntimeSubsystem.h"
#include "LightGroupsFixtureControls.h"
#include "LightGroupsManagerWidget.h"
#include "Styling/CoreStyle.h"
#include "TimerManager.h"
#include "UI/FGInteractWidget.h"
#include "UObject/UnrealType.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "LightGroupsProbe"

namespace FixtureControls = LightGroups::FixtureControls;

namespace
{
    const FLinearColor SatisfactoryOrange = FLinearColor::FromSRGBColor(FColor(232, 150, 67));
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
    LightChangedHandle = LightGroups::OnLightChanged.AddUObject(this, &ULightGroupsProbeWidget::RefreshLightState);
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

void ULightGroupsProbeWidget::NativeDestruct()
{
    if (!LightChangedHandle.IsValid())
    {
        Super::NativeDestruct();
        return;
    }
    RemoveManagerTab();
    LightGroups::OnLightChanged.Remove(LightChangedHandle);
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
    ALightGroupsRuntimeSubsystem* Runtime = World ? ALightGroupsRuntimeSubsystem::Find(*World) : nullptr;
    FText Group = Runtime ? Runtime->GetControllingGroupName(Light) : FText::GetEmpty();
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
    static const FName Controls[] = {FixtureControls::IntensityField, TEXT("mIntensitySlider"), TEXT("mNightOnlyMode"), TEXT("mStandbyButton"),
        TEXT("mColorSelector"), TEXT("mColorPreviewManager"), TEXT("mColor_0"), TEXT("mColor_1"),
        TEXT("mColor_2"), TEXT("mColor_3"), TEXT("mColor_4"), TEXT("mColor_5"), TEXT("mColor_6"),
        TEXT("ColorPreview_0"), TEXT("ColorPreview_1"), TEXT("ColorPreview_2"), TEXT("ColorPreview_3"),
        TEXT("ColorPreview_4"), TEXT("ColorPreview_5"), TEXT("ColorPreview_6")};
    for (FName Name : Controls)
    {
        DisableControl(Window.GetWidgetFromName(Name));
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

    const FLightGroupsSavedGroup* Group = ALightGroupsRuntimeSubsystem::FindControllingGroup(*Light);
    const bool bWasGroupControlled = !DisabledEditingControls.IsEmpty();
    const bool bGroupControlled = UpdateFixtureEditLock(*Window, *Light);
    RefreshGroupSelection();
    const FLightSourceControlData Actual = Light->GetLightControlData();
    const int32 SlotIndex = Actual.ColorSlotIndex;
    TGuardValue<bool> Refreshing(bRefreshingVanillaControls, true);
    bool bPaletteSet = false;
    if (Group)
    {
        bPaletteSet = FixtureControls::SetPalette(*Window, Group->Palette.ToArray());
    }
    else if (const AFGBuildableSubsystem* Buildables = AFGBuildableSubsystem::Get(GetWorld()))
    {
        bPaletteSet = FixtureControls::SetPalette(*Window, Buildables->GetBuildableLightColorSlots());
    }
    // On open the Blueprint can already have the right control data and still show stale readouts.
    const bool bSettingsRefreshed = FixtureControls::RefreshSettings(*Window, Actual, bGroupControlled || bWasGroupControlled);
    if (bGroupControlled || bWasGroupControlled)
    {
        FixtureControls::RefreshStandby(*Window, !Light->IsLightEnabled());
    }
    if (!bSettingsRefreshed && !bPaletteSet)
    {
        return;
    }

    FixtureControls::RenderPreviewColor(*Window, SlotIndex);
    FixtureControls::RefreshPresetSelection(*Window, SlotIndex);
    if (bGroupControlled)
    {
        FixtureControls::SyncLockedFixtureIntensity(*Window, Actual);
    }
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
            if (ALightGroupsRuntimeSubsystem* Runtime = ALightGroupsRuntimeSubsystem::Find(*World))
            {
                Runtime->AssignGroup(*Light, GroupId);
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
