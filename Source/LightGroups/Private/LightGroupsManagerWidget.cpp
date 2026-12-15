#include "LightGroupsManagerWidget.h"

#include "LightGroupsProbeCommand.h"
#include "LightGroupsProbeWidget.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Containers/StringConv.h"
#include "Engine/World.h"
#include "FGBlueprintFunctionLibrary.h"
#include "FGGameState.h"
#include "FGHUDBase.h"
#include "FGPopupWidgetContent.h"
#include "GameFramework/PlayerController.h"
#include "Styling/CoreStyle.h"
#include "UI/FGBaseUI.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "LightGroupsManager"

namespace
{
    constexpr float ListPadding = 9.f;
    constexpr float RowPadding = 8.f;
    constexpr float ScrollbarAllowance = 8.f;
    const FLinearColor Accent = FLinearColor::FromSRGBColor(FColor(232, 150, 67));
    const FSlateRoundedBoxBrush PanelBrush(FLinearColor::FromSRGBColor(FColor(48, 48, 48)), 5.f,
        FLinearColor::FromSRGBColor(FColor(76, 76, 76)), 2.f);

    TSharedRef<SButton> Action(const FText& Label, TFunction<void()> Handler, const FSlateFontInfo* Font = nullptr)
    {
        TSharedRef<SButton> Button = SNew(SButton).Text(Label).HAlign(HAlign_Center).VAlign(VAlign_Center)
            .ContentPadding(FMargin(12.f, 5.f))
            .OnClicked_Lambda([Handler = MoveTemp(Handler)] { Handler(); return FReply::Handled(); });
        if (Font)
        {
            Button->SetContent(SNew(STextBlock).Text(Label).Font(*Font));
        }
        return Button;
    }
}

ALightGroupsProbeCommand* ULightGroupsManagerWidget::GetProbe() const
{
    UWorld* World = GetWorld();
    return World && World->GetNetMode() == NM_Standalone ? ALightGroupsProbeCommand::Find(*World) : nullptr;
}
void ULightGroupsManagerWidget::SetHost(ULightGroupsProbeWidget* Widget)
{
    Host = Widget;
}

TSharedRef<SWidget> ULightGroupsManagerWidget::RebuildWidget()
{
    const TSharedRef<SWidget> Page = SNew(SBox).WidthOverride(GroupListWidth)
        [
            SNew(SBorder).BorderImage(&PanelBrush).Padding(ListPadding)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(3, 12, 3, 14)
                [
                    SNew(STextBlock).Text(LOCTEXT("Groups", "Light Groups"))
                    .ColorAndOpacity(FSlateColor(Accent))
                    .Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 13))
                ]
                + SVerticalBox::Slot().FillHeight(1.f)
                [SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(GroupRows, SVerticalBox)]]
                + SVerticalBox::Slot().AutoHeight().Padding(2, 4, 2, 2)
                [Action(LOCTEXT("Add", "+ Add Group"), [this] { BeginEdit(0); })]
            ]
        ];
    RefreshGroups();
    return Page;
}

TSharedRef<SWidget> ULightGroupsManagerWidget::BuildFooter(
    float ControlScale, float DropdownHeight, FSlateFontInfo MenuFont, FSlateFontInfo ActionFont)
{
    MenuFont.Size *= ControlScale;
    ActionFont.Size *= ControlScale;
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 7)
        [
            SNew(SBox).HeightOverride(DropdownHeight * ControlScale)
            [
                SAssignNew(NameField, SEditableTextBox)
                .Font(MenuFont)
                .Text(FText::FromString(Draft.Name)).HintText(LOCTEXT("Name", "Group name"))
                .OnTextChanged_UObject(this, &ULightGroupsManagerWidget::OnNameChanged)
            ]
        ]
        + SVerticalBox::Slot().AutoHeight()
        [
            SNew(SBox).MinDesiredHeight(38.f * ControlScale)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1.f)
                [Action(LOCTEXT("Save", "Save"), [this] { SaveEdit(); }, &ActionFont)]
                + SHorizontalBox::Slot().FillWidth(1.f).Padding(8, 0, 0, 0)
                [
                    SNew(SBox).Visibility_Lambda([this] { return EditingId > 0 ? EVisibility::Visible : EVisibility::Collapsed; })
                    [
                        Action(LOCTEXT("Delete", "Delete"), [this] { OpenDeleteConfirmation(); }, &ActionFont)
                    ]
                ]
            ]
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
        [SNew(STextBlock).Text_Lambda([this] { return Error; }).AutoWrapText(true)];
}

void ULightGroupsManagerWidget::NotifyDraftChanged()
{
    if (ULightGroupsProbeWidget* Widget = Host.Get())
    {
        Widget->RefreshManagerDraft();
    }
}

void ULightGroupsManagerWidget::SelectPreset(int32 Index)
{
    Draft.Preset = Index;
    NotifyDraftChanged();
}

void ULightGroupsManagerWidget::ToggleNightMode()
{
    Draft.bNightOnly = !Draft.bNightOnly;
    NotifyDraftChanged();
}

void ULightGroupsManagerWidget::ToggleStandby()
{
    Draft.bEnabled = !Draft.bEnabled;
    NotifyDraftChanged();
}

void ULightGroupsManagerWidget::OpenPresetEditor(int32 PresetSlot, FLinearColor InitialColor)
{
    APlayerController* Player = GetOwningPlayer();
    if (!Player && GetWorld())
    {
        Player = GetWorld()->GetFirstPlayerController();
    }
    if (!Player || ColorPopup || !GetDraft() || UFGBlueprintFunctionLibrary::HasActivePopup(Player))
    {
        return;
    }
    UClass* PickerClass = LoadClass<UFGPopupWidgetContent>(nullptr,
        TEXT("/Game/FactoryGame/Interface/UI/InGame/ColorPicker/BPW_ColorPickerPopup.BPW_ColorPickerPopup_C"));
    const FStructProperty* StartColor = PickerClass ? FindFProperty<FStructProperty>(PickerClass, TEXT("mStartColor")) : nullptr;
    if (!StartColor || StartColor->Struct != TBaseStructure<FLinearColor>::Get())
    {
        UE_LOG(LogLightGroupsProbe, Warning, TEXT("Could not initialize the stock color picker"));
        return;
    }
    ColorPopup = CreateWidget<UFGPopupWidgetContent>(Player, PickerClass);
    if (ColorPopup)
    {
        bColorConfirmLabelSet = false;
        bColorPopupTargetsDraft = true;
        PendingPresetSlot = PresetSlot;
        *StartColor->ContainerPtrToValuePtr<FLinearColor>(ColorPopup) = InitialColor;
        FPopupClosed OnClosed;
        OnClosed.BindDynamic(this, &ULightGroupsManagerWidget::OnColorPopupClosed);
        UFGBlueprintFunctionLibrary::AddPopupWithContent(Player, LOCTEXT("SelectColor", "Select Color"), FText::GetEmpty(),
            OnClosed, ColorPopup, EKeys::Invalid, PID_OK_CANCEL, this);
        UE_LOG(LogLightGroupsProbe, Display, TEXT("Opened stock group color picker for draft %d"), EditingId);
    }
}

void ULightGroupsManagerWidget::OnColorPopupClosed(bool bConfirmed)
{
    UFGPopupWidgetContent* Popup = ColorPopup;
    ColorPopup = nullptr;
    UE_LOG(LogLightGroupsProbe, Display, TEXT("Stock group color picker closed: confirmed=%d draft=%d"), bConfirmed, EditingId);
    if (!bConfirmed || !Popup || !GetDraft() || !bColorPopupTargetsDraft)
    {
        return;
    }
    UFunction* GetColor = Popup->FindFunction(TEXT("GetColor"));
    if (GetColor && GetColor->NumParms == 1)
    {
        for (TFieldIterator<FStructProperty> Result(GetColor); Result; ++Result)
        {
            if (Result->HasAnyPropertyFlags(CPF_OutParm | CPF_ReturnParm)
                && Result->Struct == TBaseStructure<FLinearColor>::Get())
            {
                FStructOnScope Data(GetColor);
                Popup->ProcessEvent(GetColor, Data.GetStructMemory());
                const FLinearColor Color = *Result->ContainerPtrToValuePtr<FLinearColor>(Data.GetStructMemory());
                if (UWorld* World = GetWorld(); World && World->GetNetMode() == NM_Standalone)
                {
                    if (AFGGameState* State = World->GetGameState<AFGGameState>())
                    {
                        State->Server_SetBuildableLightColorSlot(static_cast<uint8>(PendingPresetSlot), Color);
                    }
                }
                UE_LOG(LogLightGroupsProbe, Display, TEXT("Confirmed stock color picker for draft %d, shared slot %d: %s"),
                    EditingId, PendingPresetSlot, *Color.ToString());
                return;
            }
        }
    }
    UE_LOG(LogLightGroupsProbe, Warning, TEXT("Could not read the stock color picker's selected color"));
}

void ULightGroupsManagerWidget::NativeTick(const FGeometry& Geometry, float DeltaSeconds)
{
    Super::NativeTick(Geometry, DeltaSeconds);
    if (!bColorConfirmLabelSet && ColorPopup && ColorPopup->mPopupWidget)
    {
        ColorPopup->mPopupWidget->SetConfirmText(LOCTEXT("ConfirmColor", "Select Color"));
        bColorConfirmLabelSet = true;
    }
}

void ULightGroupsManagerWidget::SetIntensity(float Value)
{
    Draft.Intensity = FMath::Clamp(Value, FLightGroupsSavedGroup::MinIntensity, FLightGroupsSavedGroup::MaxIntensity);
    NotifyDraftChanged();
}
void ULightGroupsManagerWidget::RefreshGroups()
{
    if (!GroupRows)
    {
        return;
    }
    GroupRows->ClearChildren();
    const ALightGroupsProbeCommand* Probe = GetProbe();
    if (!Probe)
    {
        return;
    }
    const auto& Groups = Probe->GetGroups();
    TArray<int32> Ids;
    Groups.GetKeys(Ids);
    Ids.Sort([&Groups](int32 Left, int32 Right) { return Groups.FindChecked(Left).Name < Groups.FindChecked(Right).Name; });
    for (int32 Id : Ids)
    {
        const FLightGroupsSavedGroup& Group = Groups.FindChecked(Id);
        const FText Name = FText::FromString(Group.Name);
        GroupRows->AddSlot().AutoHeight().Padding(0, 0, 0, 4)
        [
            SNew(SButton).ContentPadding(FMargin(RowPadding, 9.f))
            .ToolTipText(Name)
            .OnClicked_Lambda([this, Id] { BeginEdit(Id); return FReply::Handled(); })
            [
                SNew(STextBlock).Text(Name).WrapTextAt(GroupListWidth - 2.f * (ListPadding + RowPadding) - ScrollbarAllowance)
                .WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
                .ColorAndOpacity_Lambda([this, Id] { return FSlateColor(EditingId == Id ? Accent : FLinearColor::White); })
            ]
        ];
    }
}

void ULightGroupsManagerWidget::BeginEdit(int32 GroupId)
{
    CancelEdit();
    const ALightGroupsProbeCommand* Probe = GetProbe();
    const FLightGroupsSavedGroup* Group = Probe ? Probe->GetGroups().Find(GroupId) : nullptr;
    if (GroupId != 0 && !Group)
    {
        return;
    }
    EditingId = GroupId;
    Draft = Group ? *Group : FLightGroupsSavedGroup{};
    if (!Group)
    {
        Draft.Preset = 0;
    }
    UE_LOG(LogLightGroupsProbe, Display, TEXT("Opened group draft %d: intensity=%.3f preset=%d"),
        EditingId, Draft.Intensity, Draft.Preset);
    if (NameField)
    {
        TGuardValue<bool> Updating(bUpdatingNameField, true);
        NameField->SetText(FText::FromString(Draft.Name));
    }
    NotifyDraftChanged();
}

void ULightGroupsManagerWidget::OnNameChanged(const FText& Text)
{
    if (bUpdatingNameField || !NameField)
    {
        return;
    }

    Draft.Name = Text.ToString();
    constexpr int32 Limit = FLightGroupsSavedGroup::MaxNameLength;
    if (Draft.Name.Len() > Limit)
    {
        int32 Boundary = Limit;
        if (StringConv::IsHighSurrogate(Draft.Name[Boundary - 1]) && StringConv::IsLowSurrogate(Draft.Name[Boundary]))
        {
            --Boundary;
        }
        Draft.Name.LeftInline(Boundary);
        TGuardValue<bool> Updating(bUpdatingNameField, true);
        NameField->SetText(FText::FromString(Draft.Name));
    }
}

void ULightGroupsManagerWidget::SaveEdit()
{
    if (!NameField || EditingId == INDEX_NONE) { return; }
    Draft.Name = NameField->GetText().ToString();
    Error = LOCTEXT("Unavailable", "Light Groups is unavailable in this world.");
    if (ALightGroupsProbeCommand* Probe = GetProbe(); Probe && Probe->SaveGroup(EditingId, Draft, Error))
    {
        BeginEdit(EditingId);
        RefreshGroups();
    }
}

void ULightGroupsManagerWidget::OpenDeleteConfirmation()
{
    const ALightGroupsProbeCommand* Probe = GetProbe();
    const FLightGroupsSavedGroup* Group = Probe ? Probe->GetGroups().Find(EditingId) : nullptr;
    APlayerController* Player = GetOwningPlayer();
    if (!Player && GetWorld())
    {
        Player = GetWorld()->GetFirstPlayerController();
    }
    if (!Group || !Player || DeletingId != INDEX_NONE || UFGBlueprintFunctionLibrary::HasActivePopup(Player))
    {
        return;
    }

    const FText Name = FText::FromString(Group->Name);
    const int32 Count = Probe->CountAssignedLights(EditingId);
    const FText Message = Count > 0
        ? FText::Format(LOCTEXT("DeleteAssignedGroup",
            "{0} {0}|plural(one=light is,other=lights are) currently assigned to {1}. Are you sure you want to delete this group?\n\n"
            "The lights will be unassigned and revert to their factory default settings. Lights covered by a Lights Control Panel will use the panel's settings."),
            Count, Name)
        : FText::Format(LOCTEXT("DeleteEmptyGroup", "Are you sure you want to delete {0}?"), Name);
    Error = FText::GetEmpty();
    DeletingId = EditingId;
    FPopupClosed OnClosed;
    OnClosed.BindDynamic(this, &ULightGroupsManagerWidget::OnDeletePopupClosed);
    UFGBlueprintFunctionLibrary::AddPopupWithCloseDelegate(Player, LOCTEXT("DeleteGroupTitle", "Delete Light Group"),
        Message, OnClosed, PID_OK_CANCEL, nullptr, this, true);
}

void ULightGroupsManagerWidget::OnDeletePopupClosed(bool bConfirmed)
{
    const int32 GroupId = DeletingId;
    DeletingId = INDEX_NONE;
    if (!bConfirmed || GroupId <= 0 || GroupId != EditingId)
    {
        return;
    }
    ALightGroupsProbeCommand* Probe = GetProbe();
    if (Probe && Probe->DeleteGroup(GroupId))
    {
        CancelEdit();
        RefreshGroups();
        NotifyDraftChanged();
    }
    else
    {
        Error = LOCTEXT("DeleteUnavailable", "This group could not be deleted.");
    }
}

void ULightGroupsManagerWidget::CancelEdit()
{
    EditingId = INDEX_NONE;
    bColorPopupTargetsDraft = false;
    const bool bDeleting = DeletingId != INDEX_NONE;
    DeletingId = INDEX_NONE;
    if (ColorPopup || bDeleting)
    {
        APlayerController* Player = ColorPopup ? ColorPopup->GetOwningPlayer() : GetOwningPlayer();
        if (!Player && GetWorld())
        {
            Player = GetWorld()->GetFirstPlayerController();
        }
        AFGHUDBase* HUD = Player ? Cast<AFGHUDBase>(Player->GetHUD()) : nullptr;
        UFGBaseUI* UI = HUD ? HUD->GetBaseUI() : nullptr;
        UFGPopupWidget* Popup = UI ? UI->GetPopup() : nullptr;
        if (Popup && ((ColorPopup && Popup->mContent == ColorPopup) || (bDeleting && Popup->mInstigator == this)))
        {
            UI->ClosePopup();
        }
    }
    ColorPopup = nullptr;
    Error = FText::GetEmpty();
}

void ULightGroupsManagerWidget::ReleaseSlateResources(bool bReleaseChildren)
{
    Super::ReleaseSlateResources(bReleaseChildren);
    GroupRows.Reset();
    NameField.Reset();
}

#undef LOCTEXT_NAMESPACE
