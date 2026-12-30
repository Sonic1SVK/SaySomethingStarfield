ScriptName SSF_OptionsQuestScript extends Quest

{Say Something, Starfield: copies Gameplay Options into TESGlobal mirrors that the SFSE plugin reads.
 Uses the same proven pattern as Starlight (OnGameplayOptionChanged + GetValue -> GlobalVariable.SetValue).
 Also forwards safe gameplay events (spell cast, throwable use, combat, sit, loot) as TESGlobal counters
 so the SFSE plugin never needs version-specific event addresses.}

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

GameplayOption Property SSF_TestVoice Auto Const Mandatory
{Toggle ON to play one test voice line now (resets to OFF automatically).}
GlobalVariable Property SSF_Glob_TestVoice Auto Const Mandatory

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

GameplayOption Property SSF_ThrowEnabled Auto Const Mandatory
GlobalVariable Property SSF_Glob_ThrowEnabled Auto Const Mandatory
GameplayOption Property SSF_ThrowCooldown Auto Const Mandatory
GlobalVariable Property SSF_Glob_ThrowCooldown Auto Const Mandatory
GlobalVariable Property SSF_ThrowTriggerCounter Auto Const Mandatory
GlobalVariable Property SSF_Glob_LastThrowFormID Auto Const Mandatory
GlobalVariable Property SSF_Glob_LastThrowReason Auto Const Mandatory

GameplayOption Property SSF_PowerEnabled Auto Const Mandatory
GlobalVariable Property SSF_Glob_PowerEnabled Auto Const Mandatory
GameplayOption Property SSF_PowerCooldown Auto Const Mandatory
GlobalVariable Property SSF_Glob_PowerCooldown Auto Const Mandatory
GlobalVariable Property SSF_PowerTriggerCounter Auto Const Mandatory
GlobalVariable Property SSF_Glob_LastPowerFormID Auto Const Mandatory

GlobalVariable Property SSF_Glob_LipSyncRequest Auto Const Mandatory

float LastLipSyncRequest = 0.0
float LastTestVoice = 0.0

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
    Actor player = Game.GetPlayer()
    RegisterForGameplayOptionChangedEvent()
    RegisterForRemoteEvent(player, "OnPlayerLoadGame")
    RegisterForRemoteEvent(player, "OnCombatStateChanged")
    RegisterForRemoteEvent(player, "OnSit")
    RegisterForRemoteEvent(player, "OnItemAdded")
    RegisterForRemoteEvent(player, "OnItemRemoved")
    RegisterForRemoteEvent(player, "OnSpellCast")
    RegisterForHitEvent(player)
    AddInventoryEventFilter(None)
    StartTimer(0.25, 42)
    Sync()
EndFunction

Event OnTimer(int aiTimerID)
    If aiTimerID == 42
        CheckLipSyncRequest()
        StartTimer(0.25, 42)
    EndIf
EndEvent

Function CheckLipSyncRequest()
    If SSF_Glob_LipSyncRequest == None
        Return
    EndIf
    float req = SSF_Glob_LipSyncRequest.GetValue()
    If req > 0.0 && req != LastLipSyncRequest
        LastLipSyncRequest = req
        SSF_Glob_LipSyncRequest.SetValue(0.0)
        DoVendorLipFlap()
    ElseIf req <= 0.0
        LastLipSyncRequest = 0.0
    EndIf
EndFunction

Function DoVendorLipFlap()
    ; Vendor-only lip flap (Cassiopeia Papyrus Extender). Soft dependency:
    ; only runs when Cassiopeia DLL is installed/providing natives.
    Actor p = Game.GetPlayer()
    If p == None
        Return
    EndIf
    ; Request is emitted by C++ only for vendor DialogueMenu/BarterMenu.
    ; Simple mouth pulse approximation (not real FaceFX phonemes).
    CassiopeiaPapyrusExtender.SetMorphValue(p, "Jaw_Open", 0.55)
    Utility.Wait(0.10)
    CassiopeiaPapyrusExtender.SetMorphValue(p, "Jaw_Open", 0.15)
    Utility.Wait(0.08)
    CassiopeiaPapyrusExtender.SetMorphValue(p, "Jaw_Open", 0.45)
    Utility.Wait(0.10)
    CassiopeiaPapyrusExtender.SetMorphValue(p, "Jaw_Open", 0.10)
    Utility.Wait(0.08)
    CassiopeiaPapyrusExtender.SetMorphValue(p, "Jaw_Open", 0.35)
    Utility.Wait(0.10)
    CassiopeiaPapyrusExtender.SetMorphValue(p, "Jaw_Open", 0.0)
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

Event ObjectReference.OnItemRemoved(ObjectReference akSender, Form akBaseItem, int aiItemCount, ObjectReference akItemReference, ObjectReference akDestContainer, int aiTransferReason)
    ; Thrown grenades/mines are consumed from the player's inventory. The plugin
    ; checks the reported FormID against throwable weapon keywords, so other
    ; removals (dropped items, ammo use, food) are ignored on the C++ side.
    If akSender == Game.GetPlayer() && akBaseItem != None && akDestContainer == None
        If SSF_Glob_LastThrowFormID != None
            SSF_Glob_LastThrowFormID.SetValue(akBaseItem.GetFormID() as float)
        EndIf
        If SSF_Glob_LastThrowReason != None
            SSF_Glob_LastThrowReason.SetValue(aiTransferReason as float)
        EndIf
        If SSF_ThrowTriggerCounter != None
            SSF_ThrowTriggerCounter.SetValue(SSF_ThrowTriggerCounter.GetValue() + 1.0)
        EndIf
    EndIf
EndEvent

Event ObjectReference.OnSpellCast(ObjectReference akSender, Form akSpell)
    ; Starborn powers (ArtifactPower* spells, keyword Artifact_Power) are cast
    ; through the spell system, so OnSpellCast sees them. The plugin filters the
    ; spell FormID so ordinary spells, potions and ingredients are ignored.
    If akSender == Game.GetPlayer() && akSpell != None
        If SSF_Glob_LastPowerFormID != None
            SSF_Glob_LastPowerFormID.SetValue(akSpell.GetFormID() as float)
        EndIf
        If SSF_PowerTriggerCounter != None
            SSF_PowerTriggerCounter.SetValue(SSF_PowerTriggerCounter.GetValue() + 1.0)
        EndIf
    EndIf
EndEvent

Event Actor.OnCombatStateChanged(Actor akSender, ObjectReference akTarget, int aeCombatState)
    If akSender == Game.GetPlayer() && aeCombatState == 1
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
    CopyOption(SSF_ThrowEnabled, SSF_Glob_ThrowEnabled)
    CopyOption(SSF_ThrowCooldown, SSF_Glob_ThrowCooldown)
    CopyOption(SSF_PowerEnabled, SSF_Glob_PowerEnabled)
    CopyOption(SSF_PowerCooldown, SSF_Glob_PowerCooldown)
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
    If SSF_TestVoice != None && SSF_Glob_TestVoice != None
        float tv = SSF_TestVoice.GetValue()
        If tv > 0.0 && LastTestVoice <= 0.0
            SSF_Glob_TestVoice.SetValue(1.0)
        EndIf
        LastTestVoice = tv
    EndIf
EndFunction
