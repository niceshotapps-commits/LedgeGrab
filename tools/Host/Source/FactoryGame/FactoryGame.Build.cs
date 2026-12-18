using UnrealBuildTool;

// UBT needs a primary game module even when only compiling a plugin.
public class FactoryGame : ModuleRules
{
    public FactoryGame(ReadOnlyTargetRules target) : base(target)
    {
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
    }
}
