#include "LightGroupsManagerWidget.h"

#include "LightGroupsProbeCommand.h"
#include "LightGroupsProbeWidget.h"
#include "LightGroupsRemoteCallObject.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Containers/StringConv.h"
#include "Engine/World.h"
#include "FGBlueprintFunctionLibrary.h"
#include "FGGameState.h"
#include "FGHUDBase.h"
#include "FGPlayerController.h"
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

bool ULightGroupsManagerWidget::CanEditGroups() const
{
    return !PendingReply.IsValid() && (GetProbe() || GetRemote());
}

ALightGroupsProbeCommand* ULightGroupsManagerWidget::GetProbe() const
{
    UWorld* World = GetWorld();
    return World && World->GetNetMode() != NM_Client ? ALightGroupsProbeCommand::Find(*World) : nullptr;
}

ALightGroupsProbeState* ULightGroupsManagerWidget::GetState() const
{
    UWorld* World = GetWorld();
    ALightGroupsProbeState* State = World ? ALightGroupsProbeState::Find(*World) : nullptr;
    return State && (World->GetNetMode() == NM_Client ? State->HasRemoteState() : State->CanEditSavedState()) ? State : nullptr;
}

ULightGroupsRemoteCallObject* ULightGroupsManagerWidget::GetRemote() const
{
    UWorld* World = GetWorld();
    if (!World || World->GetNetMode() != NM_Client || !GetState())
    {
        return nullptr;
    }
    AFGPlayerController* Player = Cast<AFGPlayerController>(GetOwningPlayer());
    if (!Player)
    {
        Player = Cast<AFGPlayerController>(World->GetFirstPlayerController());
    }
    return Player ? Player->GetRemoteCallObjectOfClass<ULightGroupsRemoteCallObject>() : nullptr;
}

const TMap<int32, FLightGroupsSavedGroup>* ULightGroupsManagerWidget::GetVisibleGroups() const
{
    if (ALightGroupsProbeCommand* Probe = GetProbe())
    {
        return &Probe->GetGroups();
    }
    ALightGroupsProbeState* State = GetState();
    return State ? &State->GetGroups() : nullptr;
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
                [
                    SNew(SBox).IsEnabled_Lambda([this] { return CanEditGroups(); })
                    [Action(LOCTEXT("Add", "+ Add Group"), [this] { BeginEdit(0); })]
                ]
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
    if (!Player || ColorPopup || !GetDraft() || !CanEditGroups() || UFGBlueprintFunctionLibrary::HasActivePopup(Player))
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
        OriginalPresetColor = InitialColor;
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
                if (ULightGroupsRemoteCallObject* Remote = GetRemote())
                {
                    const int64 Id = BeginRemoteOperation(*Remote, EGroupOperation::Preset);
                    Remote->Server_SetPreset(Id, PendingPresetSlot, OriginalPresetColor, Color);
                }
                else if (UWorld* World = GetWorld(); World && World->GetNetMode() != NM_Client)
                {
                    if (AFGGameState* State = World->GetGameState<AFGGameState>())
                    {
                        State->Server_SetBuildableLightColorSlot(static_cast<uint8>(PendingPresetSlot), Color);
                    }
                }
                else
                {
                    Error = LOCTEXT("Unavailable", "Light Groups is unavailable in this world.");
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
    const TMap<int32, FLightGroupsSavedGroup>* VisibleGroups = GetVisibleGroups();
    if (!VisibleGroups)
    {
        return;
    }
    const auto& Groups = *VisibleGroups;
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
    if (!CanEditGroups())
    {
        return;
    }
    CancelEdit();
    const TMap<int32, FLightGroupsSavedGroup>* Groups = GetVisibleGroups();
    const FLightGroupsSavedGroup* Group = Groups ? Groups->Find(GroupId) : nullptr;
    if (!Group && GroupId != 0)
    {
        return;
    }
    FLightGroupsSavedGroup NewDraft;
    NewDraft.Preset = 0;
    LoadDraft(GroupId, Group ? *Group : NewDraft);
}

void ULightGroupsManagerWidget::LoadDraft(int32 GroupId, const FLightGroupsSavedGroup& Group)
{
    EditingId = GroupId;
    Draft = Group;
    if (NameField)
    {
        TGuardValue<bool> Updating(bUpdatingNameField, true);
        NameField->SetText(FText::FromString(Draft.Name));
    }
    UE_LOG(LogLightGroupsProbe, Display, TEXT("Opened group draft %d: intensity=%.3f preset=%d"),
        EditingId, Draft.Intensity, Draft.Preset);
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
    if (!NameField || EditingId == INDEX_NONE || PendingReply.IsValid()) { return; }
    Draft.Name = NameField->GetText().ToString();
    if (ULightGroupsRemoteCallObject* Remote = GetRemote())
    {
        const int64 Id = BeginRemoteOperation(*Remote, EGroupOperation::Save);
        Remote->Server_SaveGroup(Id, EditingId, Draft);
        return;
    }
    Error = LOCTEXT("Unavailable", "Light Groups is unavailable in this world.");
    if (ALightGroupsProbeCommand* Probe = GetProbe(); Probe && Probe->SaveGroup(EditingId, Draft, Error))
    {
        BeginEdit(EditingId);
        RefreshGroups();
    }
}

void ULightGroupsManagerWidget::OpenDeleteConfirmation()
{
    ALightGroupsProbeState* State = GetState();
    const FLightGroupsSavedGroup* Group = State ? State->GetGroups().Find(EditingId) : nullptr;
    APlayerController* Player = GetOwningPlayer();
    if (!Player && GetWorld())
    {
        Player = GetWorld()->GetFirstPlayerController();
    }
    if (!Group || !Player || !CanEditGroups() || DeletingId != INDEX_NONE || UFGBlueprintFunctionLibrary::HasActivePopup(Player))
    {
        return;
    }

    const FText Name = FText::FromString(Group->Name);
    const int32 Count = State->CountAssignedLights(EditingId);
    const FText Message = Count > 0
        ? FText::Format(LOCTEXT("DeleteAssignedGroup",
            "{0} {0}|plural(one=light is,other=lights are) currently assigned to {1}. Are you sure you want to delete this group?\n\n"
            "The lights will be unassigned and revert to their factory default settings. Lights covered by a Lights Control Panel will use the panel's settings."),
            Count, Name)
        : FText::Format(LOCTEXT("DeleteEmptyGroup", "Are you sure you want to delete {0}?"), Name);
    Error = FText::GetEmpty();
    DeletingId = EditingId;
    DeleteMemberCount = Count;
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
    if (ULightGroupsRemoteCallObject* Remote = GetRemote())
    {
        const int64 Id = BeginRemoteOperation(*Remote, EGroupOperation::Delete);
        Remote->Server_DeleteGroup(Id, GroupId, Draft.Revision, DeleteMemberCount);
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

int64 ULightGroupsManagerWidget::BeginRemoteOperation(ULightGroupsRemoteCallObject& Remote, EGroupOperation Operation)
{
    PendingOperation = Operation;
    PendingRequestId = Remote.NextRequestId();
    PendingRemote = &Remote;
    PendingReply = Remote.OnGroupOperationFinished.AddUObject(this, &ULightGroupsManagerWidget::OnRemoteOperationFinished);
    Error = FText::GetEmpty();
    NotifyDraftChanged();
    return PendingRequestId;
}

void ULightGroupsManagerWidget::ClearRemoteOperation()
{
    if (ULightGroupsRemoteCallObject* Remote = PendingRemote.Get())
    {
        Remote->OnGroupOperationFinished.Remove(PendingReply);
    }
    PendingRemote.Reset();
    PendingReply.Reset();
    PendingRequestId = 0;
}

void ULightGroupsManagerWidget::OnRemoteOperationFinished(
    int64 Id, int32 GroupId, const FLightGroupsSavedGroup& Group, const FText& Reason)
{
    if (Id != PendingRequestId)
    {
        return;
    }
    ClearRemoteOperation();
    if (!Reason.IsEmpty())
    {
        Error = Reason;
    }
    else if (PendingOperation == EGroupOperation::Save)
    {
        LoadDraft(GroupId, Group);
        return;
    }
    else if (PendingOperation == EGroupOperation::Delete)
    {
        CancelEdit();
    }
    NotifyDraftChanged();
}

void ULightGroupsManagerWidget::CancelEdit()
{
    ClearRemoteOperation();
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
