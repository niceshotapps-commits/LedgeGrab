using UnrealBuildTool;

// Match the modular shipping target in the SML 3.12 starter project.
// Only LedgeGrab is built. No host executable or game code is distributed.
public abstract class LedgeGrabClientTarget : TargetRules
{
    protected LedgeGrabClientTarget(TargetInfo target) : base(target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
        BuildEnvironment = TargetBuildEnvironment.Shared;
        LinkType = TargetLinkType.Modular;
        bIsPublicBuild = true;
        bOverrideAppNameForSharedBuild = true;
        bOverrideBuildEnvironment = true;
        bUseLoggingInShipping = true;
        bUseConsoleInShipping = true;
        bUseChecksInShipping = true;
        bAllowGeneratedIniWhenCooked = true;
        bWithPushModel = true;
        GlobalDefinitions.Add("UE_WITH_CHEAT_MANAGER=1");
        ExtraModuleNames.Add("FactoryGame");
    }
}

public class FactoryGameSteamTarget : LedgeGrabClientTarget
{
    public FactoryGameSteamTarget(TargetInfo target) : base(target)
    {
        GlobalDefinitions.Add("STOREFRONT_ID=steam");
        GlobalDefinitions.Add("UE_PROJECT_STEAMSHIPPINGID=526870");
    }
}
