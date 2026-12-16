#pragma once

#include "Blueprint/UserWidget.h"
#include "Components/EditableText.h"
#include "Components/Slider.h"
#include "Engine/TimerHandle.h"
#include "Types/SlateEnums.h"
#include "LightGroupsProbeWidget.generated.h"

class AFGBuildableLightSource;
class UButton;
class UComboBoxString;
class UFGInteractWidget;
class UImage;
class UTextBlock;
class ULightGroupsManagerWidget;
class ULightGroupsDraftInput;
class UCanvasPanel;
class UNamedSlot;

UCLASS()
class ULightGroupsProbeWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    void RefreshManagerDraft();
    UFUNCTION()
    void OpenManagerTab();
    UFUNCTION()
    void OpenFixtureTab();

protected:
    TSharedRef<SWidget> RebuildWidget() override;
    void NativeConstruct() override;
    void NativeDestruct() override;
    void ReleaseSlateResources(bool bReleaseChildren) override;

private:
    static constexpr float FixturePanelWidth = 408.f;
    static constexpr float FixtureDropdownHeight = 32.f;

    AActor* GetTarget() const;
    UFUNCTION()
    void OnGroupSelected(FString Choice, ESelectInfo::Type SelectionType);
    UFUNCTION()
    void OnClearGroup();
    void SetGroupAssignment(int32 GroupId);
    UFUNCTION()
    void RefreshGroupSelection();
    void RefreshLightState(const AFGBuildableLightSource& Light);
    void RefreshRemoteState(UWorld& World);
    void QueuePreviewUpdate();
    void UpdateVanillaPreview();
    bool UpdateFixtureEditLock(UFGInteractWidget& Window, AFGBuildableLightSource& Light);
    void ReleaseFixtureEditLock();
    void InstallManagerTab();
    void SelectTab(int32 Index);
    void RemoveManagerTab();
    void EnterManager();
    void LeaveManager();
    UFUNCTION()
    void OnDraftPaletteChanged();
    void SyncDraftPresentation();
    bool CanChangeDraftControls() const;
    void OnDraftNightOnlyClicked();
    void OnDraftStandbyClicked();
    UFUNCTION()
    void OnDraftIntensityChanged(float Value);
    UFUNCTION()
    void OnDraftIntensityCommitted(const FText& Text, ETextCommit::Type Method);

    FDelegateHandle LightChangedHandle;
    FDelegateHandle RemoteStateHandle;
    FTimerHandle PreviewUpdateHandle;
    FTimerHandle ManagerSetupHandle;
    TArray<TWeakObjectPtr<UWidget>> DisabledEditingControls;
    TWeakObjectPtr<UTextBlock> GroupControlMessage;
    UPROPERTY(Transient)
    TObjectPtr<UComboBoxString> GroupDropdown;
    UPROPERTY(Transient)
    TObjectPtr<UButton> ClearGroupButton;
    UPROPERTY(Transient)
    TObjectPtr<UUserWidget> GroupLabelWidget;
    UPROPERTY(Transient)
    TObjectPtr<ULightGroupsManagerWidget> ManagerWidget;
    UPROPERTY(Transient)
    TObjectPtr<UFGInteractWidget> DraftWindow;
    TWeakObjectPtr<UUserWidget> WindowFrame;
    TWeakObjectPtr<UNamedSlot> FixtureBody;
    TWeakObjectPtr<UImage> FixtureTabBackground;
    TWeakObjectPtr<UImage> ManagerTabBackground;
    TWeakObjectPtr<UCanvasPanel> NativeCanvas;
    TWeakObjectPtr<USlider> DraftSlider;
    TWeakObjectPtr<UEditableText> DraftIntensityField;
    TWeakObjectPtr<UTextBlock> DraftPreviewIntensity;
    TWeakObjectPtr<UImage> DraftPreviewSwatch;
    TWeakObjectPtr<UImage> DraftOrb;
    FText DraftIntensityPercentage;
    UPROPERTY(Transient)
    TArray<TObjectPtr<ULightGroupsDraftInput>> DraftInputs;
    TArray<TWeakObjectPtr<UWidget>> TabInputs;
    ESlateVisibility FixtureBodyVisibility = ESlateVisibility::Visible;
    int32 ManagerTabIndex = INDEX_NONE;
    int32 ManagerSetupAttempts = 0;
    TMap<FString, int32> GroupOptions;

    bool bRefreshingGroupSelection = false;
    bool bRefreshingVanillaControls = false;
    bool bManagerOpen = false;
};
