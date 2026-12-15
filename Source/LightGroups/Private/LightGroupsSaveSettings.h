#pragma once

#include "Settings/FGUserSettingCategory.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "LightGroupsSaveSettings.generated.h"

class USMLSessionSetting;

UCLASS()
class ULightGroupsSettingsCategory : public UFGUserSettingCategory
{
    GENERATED_BODY()

public:
    ULightGroupsSettingsCategory();
};

UCLASS()
class ULightGroupsControlSettingsCategory : public UFGUserSettingCategory
{
    GENERATED_BODY()

public:
    ULightGroupsControlSettingsCategory();
};

UCLASS()
class ULightGroupsSaveSettings : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    static constexpr const TCHAR* PriorityId = TEXT("LightGroups.ControlPriority");
    static constexpr int32 PanelPriority = 0;
    static constexpr int32 GroupPriority = 1;

    bool ShouldCreateSubsystem(UObject* Outer) const override;
    void Initialize(FSubsystemCollectionBase& Collection) override;
    void Deinitialize() override;

private:
    UPROPERTY()
    TObjectPtr<USMLSessionSetting> PrioritySetting;
};
