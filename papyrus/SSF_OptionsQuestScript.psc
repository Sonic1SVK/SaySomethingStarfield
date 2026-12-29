ScriptName SSF_OptionsQuestScript extends Quest

{Say Something, Starfield: copies Gameplay Options into TESGlobal mirrors that the SFSE plugin reads.
 Uses the same proven pattern as Starlight (OnGameplayOptionChanged + GetValue -> GlobalVariable.SetValue).}

GameplayOption Property SSF_Enabled Auto Const Mandatory
{Master enable/disable for Say Something voice lines}
GlobalVariable Property SSF_Glob_Enabled Auto Const Mandatory

GameplayOption Property SSF_VoiceMode Auto Const Mandatory
{0 Off, 1 Generic Female Even-Toned, 2 Generic Male Even-Toned, 3 Player Voice Female, 4 Player Voice Male, 5 Random Supported}
GlobalVariable Property SSF_Glob_VoiceMode Auto Const Mandatory

GameplayOption Property SSF_SpeakChance Auto Const Mandatory
{0-100 percent chance to speak on a supported menu open}
GlobalVariable Property SSF_Glob_SpeakChance Auto Const Mandatory

GameplayOption Property SSF_CooldownSeconds Auto Const Mandatory
{Minimum seconds between spoken lines}
GlobalVariable Property SSF_Glob_Cooldown Auto Const Mandatory
GlobalVariable Property SSF_CombatTriggerCounter Auto Const Mandatory
GlobalVariable Property SSF_VehicleTriggerCounter Auto Const Mandatory
GlobalVariable Property SSF_VolumeGlobal Auto Const Mandatory
GlobalVariable Property SSF_Glob_ClearLog Auto Const Mandatory

GameplayOption Property SSF_Volume Auto Const Mandatory
{Playback volume in percent (10-200).}

GameplayOption Property SSF_ClearLog Auto Const Mandatory
{Toggle ON to clear SaySomethingStarfield.log (resets to OFF automatically).}

GameplayOption Property SSF_CombatEnabled Auto Const Mandatory
GlobalVariable Property SSF_Glob_CombatEnabled Auto Const Mandatory
GameplayOption Property SSF_CombatCooldown Auto Const Mandatory
GlobalVariable Property SSF_Glob_CombatCooldown Auto Const Mandatory

GameplayOption Property SSF_HitEnabled Auto Const Mandatory
GlobalVariable Property SSF_Glob_HitEnabled Auto Const Mandatory
GameplayOption Property SSF_HitCooldown Auto Const Mandatory
GlobalVariable Property SSF_Glob_HitCooldown Auto Const Mandatory

GameplayOption Property SSF_VehicleEnabled Auto Const Mandatory
GlobalVariable Property SSF_Glob_VehicleEnabled Auto Const Mandatory
GameplayOption Property SSF_VehicleCooldown Auto Const Mandatory
GlobalVariable Property SSF_Glob_VehicleCooldown Auto Const Mandatory

GameplayOption Property SSF_OxygenEnabled Auto Const Mandatory
GlobalVariable Property SSF_Glob_OxygenEnabled Auto Const Mandatory
GameplayOption Property SSF_OxygenCooldown Auto Const Mandatory
GlobalVariable Property SSF_Glob_OxygenCooldown Auto Const Mandatory

GameplayOption Property SSF_HazardEnabled Auto Const Mandatory
GlobalVariable Property SSF_Glob_HazardEnabled Auto Const Mandatory
GameplayOption Property SSF_HazardCooldown Auto Const Mandatory
GlobalVariable Property SSF_Glob_HazardCooldown Auto Const Mandatory

GameplayOption Property SSF_EnableLoot Auto Const Mandatory
GlobalVariable Property SSF_Glob_EnableLoot Auto Const Mandatory
GameplayOption Property SSF_LootCooldown Auto Const Mandatory
GlobalVariable Property SSF_Glob_LootCooldown Auto Const Mandatory
GlobalVariable Property SSF_Glob_LastLootFormID Auto Const Mandatory
GlobalVariable Property SSF_Glob_LootTriggerCounter Auto Const Mandatory

Event OnQuestInit()
    RegisterEvents()
EndEvent

Event Actor.OnPlayerLoadGame(Actor akSender)
    RegisterEvents()
EndEvent

Event Actor.OnSit(Actor akSender, ObjectReference akFurniture)
    ; Vehicle/pilot-seat boarding: signal the SFSE plugin to consider a vehicle trigger.
    ; Ignore ordinary benches/chairs. The plugin confirms real vehicle context.
    If akSender == Game.GetPlayer()
        If SSF_VehicleTriggerCounter != None
            SpaceshipReference ship = akSender.GetSpaceship()
            If ship != None
                ; Ship pilot seat / ship furniture sit: let plugin confirm piloting.
                SSF_VehicleTriggerCounter.SetValue(SSF_VehicleTriggerCounter.GetValue() + 1.0)
            EndIf
            ; REV-8/ground vehicles: C++ PlayerCamera kVehicle fallback handles them.
        EndIf
    EndIf
EndEvent

Event OnGameplayOptionChanged(GameplayOption[] aChangedOptions)
    Sync()
    GameplayOption.NotifyGameplayOptionUpdateFinished()
EndEvent

Function RegisterEvents()
    RegisterForGameplayOptionChangedEvent()
    RegisterForRemoteEvent(Game.GetPlayer(), "OnPlayerLoadGame")
    RegisterForRemoteEvent(Game.GetPlayer(), "OnCombatStateChanged")
    RegisterForRemoteEvent(Game.GetPlayer(), "OnSit")
    RegisterForRemoteEvent(Game.GetPlayer(), "OnItemAdded")
    RegisterForHitEvent(Game.GetPlayer())
    AddInventoryEventFilter(None)
    Sync()
EndFunction

Event ObjectReference.OnItemAdded(ObjectReference akSender, Form akBaseItem, int aiItemCount, ObjectReference akItemReference, ObjectReference akSourceContainer, int aiTransferReason)
    If akSender == Game.GetPlayer() && akSourceContainer != None && akBaseItem != None
        If SSF_Glob_LastLootFormID != None
            SSF_Glob_LastLootFormID.SetValue(akBaseItem.GetFormID() as float)
        EndIf
        If SSF_Glob_LootTriggerCounter != None
            SSF_Glob_LootTriggerCounter.SetValue(SSF_Glob_LootTriggerCounter.GetValue() + 1.0)
        EndIf
    EndIf
EndEvent

Event Actor.OnCombatStateChanged(Actor akSender, Actor akTarget, int aeCombatState)
    If aeCombatState == 1
        IncrementCombatTriggerCounter()
    EndIf
EndEvent

Function IncrementCombatTriggerCounter()
    If SSF_CombatTriggerCounter != None
        SSF_CombatTriggerCounter.SetValue(SSF_CombatTriggerCounter.GetValue() + 1)
    EndIf
EndFunction

Event OnHit(ObjectReference akTarget, ObjectReference akAggressor, Form akSource, Projectile akProjectile, bool abPowerAttack, bool abSneakAttack, bool abBashAttack, bool abHitBlocked, string apMaterial)
    RegisterForHitEvent(Game.GetPlayer())
    If akTarget == Game.GetPlayer()
        IncrementCombatTriggerCounter()
    EndIf
EndEvent

Function CopyOption(GameplayOption akOption, GlobalVariable akGlobal)
    If akOption != None && akGlobal != None
        akGlobal.SetValue(akOption.GetValue())
    EndIf
EndFunction

Function Sync()
    CopyOption(SSF_Enabled, SSF_Glob_Enabled)
    CopyOption(SSF_CombatEnabled, SSF_Glob_CombatEnabled)
    CopyOption(SSF_CombatCooldown, SSF_Glob_CombatCooldown)
    CopyOption(SSF_HitEnabled, SSF_Glob_HitEnabled)
    CopyOption(SSF_HitCooldown, SSF_Glob_HitCooldown)
    CopyOption(SSF_VehicleEnabled, SSF_Glob_VehicleEnabled)
    CopyOption(SSF_VehicleCooldown, SSF_Glob_VehicleCooldown)
    CopyOption(SSF_OxygenEnabled, SSF_Glob_OxygenEnabled)
    CopyOption(SSF_OxygenCooldown, SSF_Glob_OxygenCooldown)
    CopyOption(SSF_HazardEnabled, SSF_Glob_HazardEnabled)
    CopyOption(SSF_HazardCooldown, SSF_Glob_HazardCooldown)
    CopyOption(SSF_EnableLoot, SSF_Glob_EnableLoot)
    CopyOption(SSF_LootCooldown, SSF_Glob_LootCooldown)
    If SSF_VoiceMode != None && SSF_Glob_VoiceMode != None
        SSF_Glob_VoiceMode.SetValue(SSF_VoiceMode.GetValue())
    EndIf
    If SSF_SpeakChance != None && SSF_Glob_SpeakChance != None
        SSF_Glob_SpeakChance.SetValue(SSF_SpeakChance.GetValue())
    EndIf
    If SSF_CooldownSeconds != None && SSF_Glob_Cooldown != None
        SSF_Glob_Cooldown.SetValue(SSF_CooldownSeconds.GetValue())
    EndIf
    If SSF_Volume != None && SSF_VolumeGlobal != None
        SSF_VolumeGlobal.SetValue(SSF_Volume.GetValue())
    EndIf
    If SSF_ClearLog != None && SSF_Glob_ClearLog != None
        SSF_Glob_ClearLog.SetValue(SSF_ClearLog.GetValue())
    EndIf
EndFunction
