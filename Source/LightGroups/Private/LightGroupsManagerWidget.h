#pragma once

#include "Blueprint/UserWidget.h"
#include "LightGroupsProbeState.h"
#include "Styling/SlateTypes.h"
#include "LightGroupsManagerWidget.generated.h"

class ALightGroupsRuntimeSubsystem;
class UFGPopupWidgetContent;
class SVerticalBox;
class SEditableTextBox;
class ULightGroupsProbeWidget;
class ULightGroupsRemoteCallObject;

class ULightGroupsManagerWidget;

UCLASS()
class ULightGroupsPickerReply : public UObject
{
    GENERATED_BODY()

public:
    TWeakObjectPtr<ULightGroupsManagerWidget> Manager;
    int32 Slot = INDEX_NONE;

    UFUNCTION()
    void OnClosed(bool bConfirmed);
};

UCLASS()
class ULightGroupsManagerWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    static constexpr float GroupListWidth = 178.f;
    bool CanEditGroups() const;
    void RefreshGroups();
    void SetHost(ULightGroupsProbeWidget* Widget);
    TSharedRef<SWidget> BuildFooter(float ControlScale, float DropdownHeight, FSlateFontInfo MenuFont, FSlateFontInfo ActionFont);
    const FLightGroupsSavedGroup* GetDraft() const { return EditingId != INDEX_NONE ? &Draft : nullptr; }
    void SelectPreset(int32 Index);
    void ToggleNightMode();
    void ToggleStandby();
    void OpenPresetEditor(int32 PresetSlot);
    void CancelEdit();
    void SetIntensity(float Value);

protected:
    TSharedRef<SWidget> RebuildWidget() override;
    void NativeTick(const FGeometry& Geometry, float DeltaSeconds) override;
    void ReleaseSlateResources(bool bReleaseChildren) override;

private:
    friend class ULightGroupsPickerReply;
    enum class EGroupOperation { Save, Delete };
    ALightGroupsRuntimeSubsystem* GetRuntime() const;
    ALightGroupsProbeState* GetState() const;
    ULightGroupsRemoteCallObject* GetRemote() const;
    const TMap<int32, FLightGroupsSavedGroup>* GetVisibleGroups() const;
    void BeginEdit(int32 GroupId);
    void LoadDraft(int32 GroupId, const FLightGroupsSavedGroup& Group);
    void OnNameChanged(const FText& Text);
    void SaveEdit();
    int64 BeginRemoteOperation(ULightGroupsRemoteCallObject& Remote, EGroupOperation Operation);
    void ClearRemoteOperation();
    void OnRemoteOperationFinished(int64 Id, int32 GroupId, const FLightGroupsSavedGroup& Group, const FText& Reason);
    void OpenDeleteConfirmation();
    UFUNCTION()
    void OnDeletePopupClosed(bool bConfirmed);
    void OnColorPopupClosed(const ULightGroupsPickerReply& Reply, bool bConfirmed);
    void NotifyDraftChanged();

    TSharedPtr<SVerticalBox> GroupRows;
    TSharedPtr<SEditableTextBox> NameField;
    bool bUpdatingNameField = false;
    TWeakObjectPtr<ULightGroupsProbeWidget> Host;
    UPROPERTY(Transient)
    TObjectPtr<UFGPopupWidgetContent> ColorPopup;
    bool bColorConfirmLabelSet = false;
    UPROPERTY(Transient)
    TObjectPtr<ULightGroupsPickerReply> PickerReply;
    FLightGroupsSavedGroup Draft;
    FText Error;
    int32 EditingId = INDEX_NONE;
    int32 DeletingId = INDEX_NONE;
    int32 DeleteMemberCount = 0;
    int64 PendingRequestId = 0;
    EGroupOperation PendingOperation = EGroupOperation::Save;
    TWeakObjectPtr<ULightGroupsRemoteCallObject> PendingRemote;
    FDelegateHandle PendingReply;
};
