using UnrealBuildTool;

public class LightGroups : ModuleRules
{
    public LightGroups(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "FactoryGame", "SML", "DummyHeaders",
            "DeveloperSettings", "PhysicsCore", "InputCore", "GeometryCollectionEngine",
            "AnimGraphRuntime", "AssetRegistry", "NavigationSystem", "AIModule", "GameplayTasks",
            "SlateCore", "Slate", "AppFramework", "UMG", "RenderCore", "CinematicCamera", "Foliage", "NetCore",
            "GameplayTags", "Json", "JsonUtilities"
        });
    }
}
