using UnrealBuildTool;

public class LightGroups : ModuleRules
{
    public LightGroups(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "FactoryGame", "SML",
            "InputCore", "SlateCore", "Slate", "UMG", "NetCore"
        });
    }
}
