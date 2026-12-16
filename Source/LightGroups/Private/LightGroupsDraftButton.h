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
    using FAction = void (ULightGroupsProbeWidget::*)();
    void BindAction(ULightGroupsProbeWidget& Widget, FAction InAction);

private:
    UFUNCTION()
    void HandleClick();

    TWeakObjectPtr<ULightGroupsProbeWidget> Host;
    FAction Action = nullptr;
};
