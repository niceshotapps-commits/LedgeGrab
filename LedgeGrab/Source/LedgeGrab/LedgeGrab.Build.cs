using UnrealBuildTool;

public class LedgeGrab : ModuleRules
{
    public LedgeGrab(ReadOnlyTargetRules target) : base(target)
    {
        PCHUsage = PCHUsageMode.NoPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "NetCore", "AssetRegistry", "PhysicsCore" });
        if (System.IO.File.Exists(System.IO.Path.Combine(ModuleDirectory, "Private", "Smoke.inl")))
            PrivateDependencyModuleNames.Add("UMG");
    }
}
