#pragma once

#include "Components/Button.h"
#include "LightGroupsDraftButton.generated.h"

class ULightGroupsProbeWidget;

UCLASS()
class ULightGroupsDraftInput : public UObject
{
    GENERATED_BODY()

public:
    bool Bind(UWidget& Control, FName Event, TFunction<void()> Action);

private:
    UFUNCTION()
    void HandleClick();

    TFunction<void()> DraftAction;
};

UCLASS()
class ULightGroupsDraftButton : public UButton
{
    GENERATED_BODY()

public:
    void BindTab(ULightGroupsProbeWidget& Widget, bool bManagerTab);

private:
    void PrepareInput();
    UFUNCTION()
    void HandleClick();

    TWeakObjectPtr<ULightGroupsProbeWidget> Host;
    bool bOpensManager = false;
};
