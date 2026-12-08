#include "System/knightGameplayTags.h"

namespace knightGameplayTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Move, "InputTag.Move", "Movement input, handled natively.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Move_Vertical, "InputTag.Move.Vertical", "Ascend and descend during boost flight, handled natively.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Look, "InputTag.Look", "Camera input, handled natively.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Look_Mouse, "InputTag.Look.Mouse", "Mouse camera input, handled natively.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Run, "InputTag.Run", "Run while held, or toggle when the run toggle setting is on. Handled natively.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Attack_Primary, "InputTag.Attack.Primary", "Greatsword main attack. Hold to charge.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Attack_Secondary, "InputTag.Attack.Secondary", "Greatsword secondary attack.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Guard, "InputTag.Guard", "Guard. Pressing on an incoming hit is a parry.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Boost, "InputTag.Boost", "Boost dash and evasive boost.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Flight, "InputTag.Flight", "Toggle boost flight.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_LockOn, "InputTag.LockOn", "Toggle target lock.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_LockOn_SwitchLeft, "InputTag.LockOn.SwitchLeft", "Switch to the target point on the left.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_LockOn_SwitchRight, "InputTag.LockOn.SwitchRight", "Switch to the target point on the right.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Interact, "InputTag.Interact", "Interact with gathering points and raid exits.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_Item_Use, "InputTag.Item.Use", "Use the selected consumable.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputTag_StanceSwitch, "InputTag.StanceSwitch", "Switch between one-handed and two-handed stance.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Attack, "Ability.Attack", "Any attack ability.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Attack_Charge, "Ability.Attack.Charge", "Charged greatsword attack.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Attack_Ranged, "Ability.Attack.Ranged", "Monster attack used from range (StateTree ranged branch).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Attack_Approach, "Ability.Attack.Approach", "Monster attack or move that closes in on the target (charge, grab, cover flank). Not counted as a ranged harass attack (MonsterDefinition.MaxRangedAttackStreak).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Move, "Ability.Move", "Monster movement action (step back, strafe). Not drawn with attacks; the StateTree picks it by this tag.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Move_Retreat, "Ability.Move.Retreat", "Monster backs away after an attack (StateTree Recover state).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Move_Strafe, "Ability.Move.Strafe", "Monster circles the target while every attack is on cooldown (StateTree Spacing state).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Punish_Repair, "Ability.Punish.Repair", "Monster attack used to punish a repairing target (StateTree Punish state). Still a normal attack too.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Punish_Flee, "Ability.Punish.Flee", "Monster gap closer used when the target keeps running away (StateTree Punish state). Still a normal attack too.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Punish_Guard, "Ability.Punish.Guard", "Guard-breaking monster attack used when the target holds guard too long (StateTree Punish state). Still a normal attack too.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Guard, "Ability.Guard", "Guard and parry ability.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Boost_Dash, "Ability.Boost.Dash", "Boost dash ability.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Boost_Flight, "Ability.Boost.Flight", "Boost flight ability.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_HitReact, "Ability.HitReact", "Hit reaction ability, activated by damage events.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Death, "Ability.Death", "Death ability, activated when Health reaches zero.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Item_RepairKit, "Ability.Item.RepairKit", "Repair kit use (heals Health and the lowest parts first).");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_ActivateFail_Cost, "Ability.ActivateFail.Cost", "Activation failed: cost not met.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_ActivateFail_Cooldown, "Ability.ActivateFail.Cooldown", "Activation failed: on cooldown.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_ActivateFail_TagsBlocked, "Ability.ActivateFail.TagsBlocked", "Activation failed: blocked by tags.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_ActivateFail_TagsMissing, "Ability.ActivateFail.TagsMissing", "Activation failed: required tags missing.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_ActivateFail_ActivationGroup, "Ability.ActivateFail.ActivationGroup", "Activation failed: an exclusive ability is running.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_InputBlocked, "State.InputBlocked", "Ability input is ignored and cleared (death, cinematics, menus).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Dead, "State.Dead", "Health reached zero.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Invulnerable, "State.Invulnerable", "Hits are ignored (evasion frames, cinematics).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_SuperArmor, "State.SuperArmor", "Damage applies but no hit reaction plays.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Guarding, "State.Guarding", "Guard is raised.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Parrying, "State.Parrying", "Parry window is active.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Unguardable, "State.Unguardable", "On an attacker: its hits ignore a normal guard (a perfect guard still works).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Charging, "State.Charging", "Holding a charged attack.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Sprinting, "State.Sprinting", "Run key held, or run toggled on (AknightCharacter). The attack key does the run attack instead of light step 1.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Boosting, "State.Boosting", "Boost dash in progress.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Rolling, "State.Rolling", "Dodge roll in progress (knightGameplayAbility_BoostDash). The third-person camera keeps its current follow lag (FreezeLagTags).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Flying, "State.Flying", "Boost flight movement mode.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Airborne, "State.Airborne", "Not on the ground for any reason.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_LockedOn, "State.LockedOn", "The player has a lock-on target (drives the lock-on camera mode).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_LockOn_Blocked, "State.LockOn.Blocked", "The player cannot lock on (monster darkness covers the view). The current lock-on is released.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Overheated, "State.Overheated", "Boost gauge is depleted and recovering.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Repairing, "State.Repairing", "Using a repair kit (walk only, no attack, guard or quickstep).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_HitReact, "State.HitReact", "Any hit reaction is playing.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_HitReact_Flinch, "State.HitReact.Flinch", "Light hit reaction.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_HitReact_Stagger, "State.HitReact.Stagger", "Poise broken.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_HitReact_Knockdown, "State.HitReact.Knockdown", "Knocked to the ground.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_HitReact_Groggy, "State.HitReact.Groggy", "Player poise broken: stunned for a while (start, loop, end).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_Enraged, "State.Monster.Enraged", "Monster rage state.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_Exhausted, "State.Monster.Exhausted", "Monster fatigue state.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_Airborne, "State.Monster.Airborne", "Flying monster is in its air turn (ground attacks blocked, air attacks allowed).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_LastAirAttack, "State.Monster.LastAirAttack", "The next air attack is the last one of this air turn (attacks that end the air turn require it, e.g. the tornado).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_Aiming, "State.Monster.Aiming", "An attack owns aiming; AI turn montages must not replace its animation.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_EnrageFinale, "State.Monster.EnrageFinale", "Enrage is about to end and the monster is using its finale attack (AI picks no other attack, the air turn does not land).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_CrystalAbsorbing, "State.Monster.CrystalAbsorbing", "Monster is absorbing crystals for its global ultimate (exposes the weak point that cancels it).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_HoldPosition, "State.Monster.HoldPosition", "Monster stands its ground during an attack started outside the StateTree (StateTree waits, no walking or turning).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_EnrageOpener, "State.Monster.EnrageOpener", "Enrage just started and the monster is about to use its opener attack (AI picks no other attack).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_NoFlinch, "State.Monster.NoFlinch", "Parry and part-break flinch reactions do not start (the running attack handles the parry itself, e.g. a dive).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_DiveParried, "State.Monster.DiveParried", "A dive was parried in the air: the monster is knocked back before touching the water, so landing splashes on its fall montage are skipped.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_Warning, "State.Monster.Warning", "A dodge-only attack is about to come. On the monster during the warning, for the HUD WARNING banner.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_Reacting, "State.Monster.Reacting", "Monster is in a down, flinch or roar; its StateTree waits instead of acting.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_Phase2, "State.Monster.Phase2", "Monster health fell below its Phase2HealthRatio (once per life; never removed).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_Collapsed, "State.Monster.Collapsed", "Monster lies on the ground in a deal window that is not a knockdown (glide exhausted landing).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_GettingUp, "State.Monster.GettingUp", "Monster is getting up after a knockdown or an exhausted landing (Janhyang's chest weak point is exposed).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_CoreExposed, "State.Monster.CoreExposed", "Janyeol's energy core is exposed during the hard final ultimate (the Core part is hittable and the only lock-on point).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_PassThroughPawns, "State.Monster.PassThroughPawns", "Monster's movement capsule ignores pawns (body attacks roll or charge through the player; push-out moves the player aside).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Monster_AmbushFlight, "State.Monster.AmbushFlight", "Dark ambush flight passes through the player without body push-out.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_PartBroken, "State.PartBroken", "Root for broken Knight parts (part health at or below zero).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_PartBroken_Head, "State.PartBroken.Head", "Head broken: takes more damage.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_PartBroken_Torso, "State.PartBroken.Torso", "Torso broken: lower MaxPoise.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_PartBroken_Arms, "State.PartBroken.Arms", "Arms broken: lower AttackPower.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_PartBroken_Legs, "State.PartBroken.Legs", "Legs broken: lower walk and run speed.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Stance_TwoHanded, "State.Stance.TwoHanded", "(2026-10-15) Two-handed weapon stance. Without it the Knight is one-handed. Removed when the sword is sheathed.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Stance_Switching, "State.Stance.Switching", "(2026-10-15) Stance switch montage is playing (keeps the combat stance awake).");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Window_Combo, "Window.Combo", "Buffered attack input may chain into the next attack.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Window_ComboClosed, "Window.ComboClosed", "The attack's combo window has closed (tail of the swing). Next combo steps are blocked; light attack restarts from step 1.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Window_Cancel, "Window.Cancel", "Buffered evasive input may cancel the current action.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Window_AttackCancel, "Window.AttackCancel", "A buffered light attack ends the current attack so the combo restarts (opens a little before Window.Cancel).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Window_MeleeTrace, "Window.MeleeTrace", "Weapon traces are active.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Melee_Hit, "Event.Melee.Hit", "A melee trace hit a valid target.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Damaged, "Event.Damaged", "Damage was applied to this actor.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Guarded, "Event.Guarded", "An incoming hit was guarded.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Parried, "Event.Parried", "An incoming hit was parried.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_GuardBroken, "Event.GuardBroken", "Guard was broken.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_PoiseBroken, "Event.PoiseBroken", "Poise reached zero.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_PartBroken, "Event.PartBroken", "A monster part was broken.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Death, "Event.Death", "Health reached zero.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Monster_Engaged, "Event.Monster.Engaged", "A monster found its first target (once per life; plays the encounter roar).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Parried_NoPoise, "Event.Parried.NoPoise", "Carried in an Event.Parried payload (InstigatorTags) when the parried attack itself must not reduce the attacker's poise (bParryBuildsPoise off; the team rule is checked by the monster).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Monster_TakeOff, "Event.Monster.TakeOff", "Flying monster starts its air turn (plays the take-off reaction).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Monster_Land, "Event.Monster.Land", "Flying monster ends its air turn (plays the landing reaction).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Monster_CrystalBlastStagger, "Event.Monster.CrystalBlastStagger", "A player-detonated crystal caught the monster without breaking its poise (plays the blast stagger reaction).");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(SetByCaller_Damage, "SetByCaller.Damage", "Base damage magnitude.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(SetByCaller_PoiseDamage, "SetByCaller.PoiseDamage", "Base poise damage magnitude.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(SetByCaller_Rage, "SetByCaller.Rage", "Rage added to a monster from damage it took.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(SetByCaller_MotionValue, "SetByCaller.MotionValue", "Per-attack motion value multiplier.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(SetByCaller_BoostCost, "SetByCaller.BoostCost", "Boost gauge cost.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(SetByCaller_Healing, "SetByCaller.Healing", "Health restored (repair kit).");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_Hit_Melee, "GameplayCue.Hit.Melee", "Melee hit feedback.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_Hit_Weakpoint, "GameplayCue.Hit.Weakpoint", "Weak point hit feedback.");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_Hit_Groggy, "GameplayCue.Hit.Groggy", "Big feedback when the player breaks a target's poise (groggy), parry groggy included.");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_Hit_Groggy_Release, "GameplayCue.Hit.Groggy.Release", "Burst when the groggy freeze releases (shockwave, sparks, strong shake).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_Hit_ParryCounter, "GameplayCue.Hit.ParryCounter", "Extra heavy hit feedback when a parry counter lands (sparks, heavy sound, shake).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_Guard, "GameplayCue.Guard", "Guard feedback.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_Parry, "GameplayCue.Parry", "Parry feedback.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_ParryFail, "GameplayCue.ParryFail", "A parry was attempted against an attack that cannot be parried (dull feedback so the player knows it did not count).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_PartBreak, "GameplayCue.PartBreak", "Monster part break feedback.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_Boost_Dash, "GameplayCue.Boost.Dash", "Boost dash thrusters.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_Repair_Loop, "GameplayCue.Repair.Loop", "Repair kit in use (looping, removed when the repair ends).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_Repair_Finish, "GameplayCue.Repair.Finish", "Repair kit finished and healed (one shot).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_Burn, "GameplayCue.Burn", "Burning from a fire attack (looping while the burn effect lasts).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_DustAura, "GameplayCue.DustAura", "Dust clinging to the body inside an enraged monster's dust aura (looping while the effect lasts).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_DefenseDown, "GameplayCue.DefenseDown", "Defense reduced by Heukgwan's breath or lingering ground fire (looping while the debuff lasts).");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_Combat_Hit, "Message.Combat.Hit", "Broadcast after a hit resolves.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_Combat_PartBroken, "Message.Combat.PartBroken", "Broadcast when a monster part breaks.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_Boss_PhaseChanged, "Message.Boss.PhaseChanged", "Broadcast when the boss enters a new phase.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_Boss_Enraged, "Message.Boss.Enraged", "Broadcast when the boss becomes enraged.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_Raid_PhaseChanged, "Message.Raid.PhaseChanged", "Broadcast when the raid phase changes.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_Player_Died, "Message.Player.Died", "Broadcast when the player's Knight is destroyed.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Monster_Part, "Monster.Part", "Root for monster part tags. Add specific parts in Config/Tags.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Knight_Part_Head, "Knight.Part.Head", "Knight head part (part health).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Knight_Part_Torso, "Knight.Part.Torso", "Knight torso part (part health).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Knight_Part_Arms, "Knight.Part.Arms", "Knight arms part (part health).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Knight_Part_Legs, "Knight.Part.Legs", "Knight legs part (part health).");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Item_Type_Material, "Item.Type.Material", "Monster materials and other crafting stackables.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Item_Type_Socket, "Item.Type.Socket", "Socket items held in the progression item box.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Item_Type_Part, "Item.Type.Part", "Mech armor and equipment parts.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Item_Type_Weapon, "Item.Type.Weapon", "Weapons (the greatsword and its variants).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Equipment_Slot_Head, "Equipment.Slot.Head", "Head part slot.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Equipment_Slot_Torso, "Equipment.Slot.Torso", "Torso part slot.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Equipment_Slot_Arms, "Equipment.Slot.Arms", "Arms part slot.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Equipment_Slot_Legs, "Equipment.Slot.Legs", "Legs part slot.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Equipment_Slot_Weapon, "Equipment.Slot.Weapon", "Weapon slot.");
}
