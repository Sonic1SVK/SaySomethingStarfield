ScriptName SSF_OptionsQuestScript extends Quest

{Say Something, Starfield: copies Gameplay Options into TESGlobal mirrors that the SFSE plugin reads.
 Uses the same proven pattern as Starlight (OnGameplayOptionChanged + GetValue -> GlobalVariable.SetValue).}

GameplayOption Property SSF_VoiceMode Auto Const Mandatory
{0 Off, 1 Generic Female Even-Toned, 2 Generic Male Even-Toned, 3 Player Voice Female, 4 Player Voice Male, 5 Random Supported}
GlobalVariable Property SSF_Glob_VoiceMode Auto Const Mandatory

GameplayOption Property SSF_SpeakChance Auto Const Mandatory
{0-100 percent chance to speak on a supported menu open}
GlobalVariable Property SSF_Glob_SpeakChance Auto Const Mandatory

GameplayOption Property SSF_CooldownSeconds Auto Const Mandatory
{Minimum seconds between spoken lines}
GlobalVariable Property SSF_Glob_Cooldown Auto Const Mandatory

Event OnQuestInit()
    Setup()
EndEvent

Event Actor.OnPlayerLoadGame(Actor akSender)
    Setup()
EndEvent

Event OnGameplayOptionChanged(GameplayOption[] aChangedOptions)
    Sync()
    GameplayOption.NotifyGameplayOptionUpdateFinished()
EndEvent

Function Setup()
    RegisterForGameplayOptionChangedEvent()
    RegisterForRemoteEvent(Game.GetPlayer(), "OnPlayerLoadGame")
    Sync()
EndFunction

Function Sync()
    If SSF_VoiceMode != None && SSF_Glob_VoiceMode != None
        SSF_Glob_VoiceMode.SetValue(SSF_VoiceMode.GetValue())
    EndIf
    If SSF_SpeakChance != None && SSF_Glob_SpeakChance != None
        SSF_Glob_SpeakChance.SetValue(SSF_SpeakChance.GetValue())
    EndIf
    If SSF_CooldownSeconds != None && SSF_Glob_Cooldown != None
        SSF_Glob_Cooldown.SetValue(SSF_CooldownSeconds.GetValue())
    EndIf
EndFunction
