#pragma once

#include "Blueprint/UserWidget.h"
#include "LightGroupsProbeState.h"
#include "Styling/SlateTypes.h"
#include "LightGroupsManagerWidget.generated.h"

class ALightGroupsProbeCommand;
class UFGPopupWidgetContent;
class SVerticalBox;
class SEditableTextBox;
class ULightGroupsProbeWidget;

UCLASS()
class ULightGroupsManagerWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    static constexpr float GroupListWidth = 178.f;
    void RefreshGroups();
    void SetHost(ULightGroupsProbeWidget* Widget);
    TSharedRef<SWidget> BuildFooter(float ControlScale, float DropdownHeight, FSlateFontInfo MenuFont, FSlateFontInfo ActionFont);
    const FLightGroupsSavedGroup* GetDraft() const { return EditingId != INDEX_NONE ? &Draft : nullptr; }
    void SelectPreset(int32 Index);
    void ToggleNightMode();
    void ToggleStandby();
    void OpenPresetEditor(int32 PresetSlot, FLinearColor InitialColor);
    void CancelEdit();
    void SetIntensity(float Value);

protected:
    TSharedRef<SWidget> RebuildWidget() override;
    void NativeTick(const FGeometry& Geometry, float DeltaSeconds) override;
    void ReleaseSlateResources(bool bReleaseChildren) override;

private:
    ALightGroupsProbeCommand* GetProbe() const;
    void BeginEdit(int32 GroupId);
    void OnNameChanged(const FText& Text);
    void SaveEdit();
    void OpenDeleteConfirmation();
    UFUNCTION()
    void OnDeletePopupClosed(bool bConfirmed);
    UFUNCTION()
    void OnColorPopupClosed(bool bConfirmed);
    void NotifyDraftChanged();

    TSharedPtr<SVerticalBox> GroupRows;
    TSharedPtr<SEditableTextBox> NameField;
    bool bUpdatingNameField = false;
    TWeakObjectPtr<ULightGroupsProbeWidget> Host;
    UPROPERTY(Transient)
    TObjectPtr<UFGPopupWidgetContent> ColorPopup;
    bool bColorConfirmLabelSet = false;
    bool bColorPopupTargetsDraft = false;
    int32 PendingPresetSlot = INDEX_NONE;
    FLightGroupsSavedGroup Draft;
    FText Error;
    int32 EditingId = INDEX_NONE;
    int32 DeletingId = INDEX_NONE;
};
