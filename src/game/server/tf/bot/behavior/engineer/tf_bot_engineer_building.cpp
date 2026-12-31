//========= Copyright Valve Corporation, All rights reserved. ============//
// tf_bot_engineer_building.cpp
// At building location, constructing buildings
// Michael Booth, May 2010

#include "cbase.h"
#include "nav_mesh.h"
#include "tf_player.h"
#include "tf_obj.h"
#include "tf_obj_sentrygun.h"
#include "tf_obj_dispenser.h"
#include "tf_gamerules.h"
#include "tf_weapon_builder.h"
#include "team_train_watcher.h"
#include "func_no_build.h"
#include "func_respawnroom.h"
#include "bot/tf_bot.h"
#include "bot/behavior/engineer/tf_bot_engineer_building.h"
#include "bot/behavior/engineer/tf_bot_engineer_move_to_build.h"
#include "bot/behavior/engineer/tf_bot_engineer_relocate.h"
#include "bot/behavior/engineer/tf_bot_engineer_build_teleport_exit.h"
#include "bot/behavior/engineer/tf_bot_engineer_build_sentrygun.h"
#include "bot/behavior/engineer/tf_bot_engineer_build_dispenser.h"
#include "bot/behavior/tf_bot_attack.h"
#include "bot/behavior/tf_bot_get_ammo.h"
#include "bot/map_entities/tf_bot_hint_teleporter_exit.h"
#include "bot/map_entities/tf_bot_hint_sentrygun.h"
#include "NextBotUtil.h"


ConVar tf_bot_engineer_retaliate_range( "tf_bot_engineer_retaliate_range", "750", FCVAR_CHEAT, "If attacker who destroyed sentry is closer than this, attack. Otherwise, retreat" );
ConVar tf_bot_engineer_exit_near_sentry_range( "tf_bot_engineer_exit_near_sentry_range", "2500", FCVAR_CHEAT, "Maximum travel distance between a bot's Sentry gun and its Teleporter Exit" );
ConVar tf_bot_engineer_max_carry_range( "tf_bot_engineer_max_carry_range", "5000", FCVAR_CHEAT, "If a building is farther from an Engineer bot's nest than this, destroy it instead of fetching it" );
ConVar tf_bot_engineer_max_sentry_travel_distance_to_point( "tf_bot_engineer_max_sentry_travel_distance_to_point", "2500", FCVAR_CHEAT, "Maximum travel distance between a bot's Sentry gun and the currently contested point" );

extern ConVar tf_bot_path_lookahead_range;

const int MaxPlacementAttempts = 5;


//---------------------------------------------------------------------------------------------
bool IsEngineerInDanger( CTFBot *me )
{
	return me->GetHealth() < 80 && me->GetTimeSinceLastInjury() < 3.0f;
}


//---------------------------------------------------------------------------------------------
bool IsSentryInTrouble( CObjectSentrygun *sentry )
{
	if ( sentry->HasSapper() || sentry->IsPlasmaDisabled() )
		return true;

	return !sentry->IsBuilding() && sentry->GetHealth() < sentry->GetMaxHealth() * 0.5f;
}


//---------------------------------------------------------------------------------------------
bool IsBuildingDamaged( CBaseObject *building )
{
	// must round like CBaseObject::Command_Repair(), or we never stop repairing
	return RoundFloatToInt( building->GetHealth() ) < building->GetMaxHealth();
}


//---------------------------------------------------------------------------------------------
bool DropToGround( Vector *pos )
{
	return TheNavMesh->GetSimpleGroundHeight( *pos + Vector( 0, 0, HalfHumanHeight ), &pos->z );
}


//---------------------------------------------------------------------------------------------
// Keep in sync with CBaseObject::IsPlacementPosValid()
bool IsBuildingSpaceClear( CTFBot *me, int objectType, const Vector &ground )
{
	float halfWidth = 24.0f;
	float height = 66.0f;
	if ( objectType == OBJ_DISPENSER )
	{
		height = 55.0f;
	}
	else if ( objectType == OBJ_TELEPORTER )
	{
		halfWidth = 28.0f;
		height = 12.0f;
	}

	const Vector middle = ground + Vector( 0, 0, height / 2.0f );
	if ( PointInRespawnRoom( NULL, middle ) ||
		 PointInNoBuild( ground, objectType, me->GetTeamNumber() ) ||
		 PointInNoBuild( middle, objectType, me->GetTeamNumber() ) )
	{
		return false;
	}

	const float placementError = 6.0f;
	const Vector mins( -halfWidth - placementError, -halfWidth - placementError, 0.0f );
	const Vector maxs( halfWidth + placementError, halfWidth + placementError, 0.0f );

	trace_t tr;
	UTIL_TraceHull( ground + Vector( 0, 0, StepHeight ), ground - Vector( 0, 0, TF_OBJ_GROUND_CLEARANCE ), mins, maxs, MASK_PLAYERSOLID_BRUSHONLY, me, COLLISION_GROUP_PLAYER_MOVEMENT, &tr );
	if ( tr.startsolid || !tr.DidHit() )
		return false;

	const Vector bottom = tr.endpos + Vector( 0, 0, 1.0f );
	UTIL_TraceHull( bottom, bottom, mins, maxs + Vector( 0, 0, height ), MASK_PLAYERSOLID, me, COLLISION_GROUP_PLAYER, &tr );
	if ( tr.startsolid || tr.DidHit() )
		return false;

	const float minFloorNormal = 0.65f;
	for( int i=0; i<4; ++i )
	{
		const Vector corner = bottom + Vector( ( i & 1 ) ? halfWidth : -halfWidth, ( i & 2 ) ? halfWidth : -halfWidth, 1.0f );
		UTIL_TraceLine( corner, corner - Vector( 0, 0, TF_OBJ_GROUND_CLEARANCE ), MASK_PLAYERSOLID_BRUSHONLY, me, COLLISION_GROUP_PLAYER_MOVEMENT, &tr );

		if ( tr.startsolid || !tr.DidHit() || tr.plane.normal.z < minFloorNormal )
			return false;
	}

	return true;
}


//---------------------------------------------------------------------------------------------
bool IsInBlueprintRange( CTFBot *me, const Vector &spot )
{
	const float tolerance = 35.0f;
	const Vector toSpot = spot - me->GetAbsOrigin();

	if ( fabs( toSpot.z ) > HalfHumanHeight || toSpot.AsVector2D().IsLengthGreaterThan( EngineerBlueprintRange + tolerance ) )
		return false;

	return me->IsLineOfFireClear( spot + Vector( 0, 0, 10.0f ) );
}


//---------------------------------------------------------------------------------------------
CTFWeaponBuilder *HoldBlueprintOver( CTFBot *me, int objectType, int objectMode, const Vector &spot )
{
	CTFWeaponBuilder *toolbox = dynamic_cast< CTFWeaponBuilder * >( me->GetActiveTFWeapon() );
	if ( me->m_Shared.IsCarryingObject() )
	{
		if ( !toolbox || toolbox->m_hObjectBeingBuilt == NULL || toolbox->m_hObjectBeingBuilt.Get() != me->m_Shared.GetCarriedObject() )
		{
			me->Weapon_Switch( me->Weapon_OwnsThisID( TF_WEAPON_BUILDER ) );
			return NULL;
		}
	}
	else if ( !toolbox || toolbox->GetType() != objectType || (int)toolbox->m_iObjectMode != objectMode || toolbox->m_hObjectBeingBuilt == NULL )
	{
		me->StartBuildingObjectOfType( objectType, objectMode );
		return NULL;
	}

	Vector toSpot = spot - me->GetAbsOrigin();
	toSpot.z = 0.0f;
	const float range = toSpot.NormalizeInPlace();

	if ( range > 20.0f )
	{
		me->GetBodyInterface()->AimHeadTowards( spot, IBody::CRITICAL, 1.0f, NULL, "Lining up a blueprint" );

		const float aimTolerance = 10.0f;
		if ( fabs( AngleDiff( UTIL_VecToYaw( toSpot ), me->EyeAngles().y ) ) > aimTolerance )
			return NULL;
	}

	const float slideTime = 0.15f;
	const float rangeError = range - slideTime * DotProduct( me->GetAbsVelocity(), toSpot ) - EngineerBlueprintRange;
	const float rangeTolerance = 10.0f;
	if ( fabs( rangeError ) > rangeTolerance )
	{
		me->PressCrouchButton();

		if ( me->GetFlags() & FL_DUCKING )
		{
			if ( rangeError < 0.0f )
			{
				me->PressBackwardButton();
			}
			else
			{
				me->PressForwardButton();
			}
		}

		return NULL;
	}

	return toolbox;
}


//---------------------------------------------------------------------------------------------
float ComputeSentryYaw( CTFBot *me, const Vector &spot )
{
	Vector to = GetBestEngineerObjectiveOrigin( me ) - spot;

	if ( to.AsVector2D().IsLengthLessThan( 100.0f ) )
	{
		const CTFBotArea area = me->GetAreaAt( spot );
		if ( area )
		{
			CUtlVector< CTFBotArea > invasionVector;
			area->CollectEnemyInvasionAreas( me->GetTeamNumber(), &invasionVector );
			if ( invasionVector.Count() > 0 )
			{
				to = invasionVector[ RandomInt( 0, invasionVector.Count()-1 ) ]->GetCenter() - spot;
			}
		}
	}

	if ( to.AsVector2D().IsLengthLessThan( 1.0f ) )
		return me->EyeAngles().y;

	return UTIL_VecToYaw( to );
}


//---------------------------------------------------------------------------------------------
static bool FindSpotBehindSentry( CTFBot *me, CObjectSentrygun *sentry, float minRange, float maxRange, float halfAngle, Vector *spotOut )
{
	const Vector sentryOrigin = sentry->GetAbsOrigin();
	const float rearYaw = UTIL_VecToYaw( -sentry->BodyDirection2D() );

	const int maxTries = 12;
	for( int i=0; i<maxTries; ++i )
	{
		Vector dir;
		AngleVectors( QAngle( 0, rearYaw + RandomFloat( -halfAngle, halfAngle ), 0 ), &dir );

		Vector spot = sentryOrigin + RandomFloat( minRange, maxRange ) * dir;
		if ( !DropToGround( &spot ) )
			continue;

		if ( fabs( spot.z - sentryOrigin.z ) > HumanHeight )
			continue;

		if ( !me->GetAreaAt( spot, 80.0f ) )
			continue;

		if ( !me->IsLineOfFireClear( sentry->WorldSpaceCenter(), spot + Vector( 0, 0, HalfHumanHeight ) ) )
			continue;

		*spotOut = spot;
		return true;
	}

	return false;
}


//---------------------------------------------------------------------------------------------
CTFBotEngineerBuilding::CTFBotEngineerBuilding( void )
{
	m_sentryBuildHint = NULL;
	m_hasPreciseSentrySpot = false;
	m_sentrySpot = vec3_origin;
}


//---------------------------------------------------------------------------------------------
CTFBotEngineerBuilding::CTFBotEngineerBuilding( CTFBotHintSentrygun *sentryBuildHint )
{
	m_sentryBuildHint = sentryBuildHint;
	m_hasPreciseSentrySpot = false;
	m_sentrySpot = vec3_origin;
}


//---------------------------------------------------------------------------------------------
CTFBotEngineerBuilding::CTFBotEngineerBuilding( const Vector &sentryBuildSpot )
{
	m_sentryBuildHint = NULL;
	m_hasPreciseSentrySpot = true;
	m_sentrySpot = sentryBuildSpot;
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot >	CTFBotEngineerBuilding::OnStart( CTFBot *me, Action< CTFBot > *priorAction )
{
	m_sentryTriesLeft = MaxPlacementAttempts;

	m_territoryRangeTimer.Invalidate();
	m_isSentryOutOfPosition = false;
	m_relocateTimer.Start( 15.0f );

	m_workTarget = NULL;
	m_wasInCombat = false;

	if ( m_hasPreciseSentrySpot )
	{
		m_sentryYaw = ComputeSentryYaw( me, m_sentrySpot );
	}
	else
	{
		m_sentrySpot = me->GetAbsOrigin();
		m_sentryYaw = 0.0f;
	}

	return Continue();
}


//---------------------------------------------------------------------------------------------
// Everything is built, upgrade/maintain it
// TODO: Upgrade/maintain nearby friendly buildings, too.
void CTFBotEngineerBuilding::UpgradeAndMaintainBuildings( CTFBot *me )
{
	CObjectSentrygun *mySentry = (CObjectSentrygun *)me->GetObjectOfType( OBJ_SENTRYGUN );

	if ( !mySentry )
	{
		return;
	}

	CBaseObject *target = SelectWorkTarget( me );

	if ( target != m_workTarget )
	{
		m_workTarget = target;
		m_path.Invalidate();
		m_repathTimer.Invalidate();
	}

	if ( target )
	{
		WorkOnBuilding( me, mySentry, target );
	}
	else
	{
		GuardNest( me, mySentry );
	}
}


//---------------------------------------------------------------------------------------------
CBaseObject *CTFBotEngineerBuilding::SelectWorkTarget( CTFBot *me ) const
{
	CObjectSentrygun *mySentry = (CObjectSentrygun *)me->GetObjectOfType( OBJ_SENTRYGUN );
	CBaseObject *myDispenser = me->GetObjectOfType( OBJ_DISPENSER );
	CBaseObject *myTeleportExit = me->GetObjectOfType( OBJ_TELEPORTER, MODE_TELEPORTER_EXIT );

	const float maxExitRange = 1000.0f;
	if ( mySentry && myTeleportExit && ( mySentry->GetAbsOrigin() - myTeleportExit->GetAbsOrigin() ).IsLengthGreaterThan( maxExitRange ) )
	{
		myTeleportExit = NULL;
	}

	CBaseObject *buildings[] = { mySentry, myDispenser, myTeleportExit };
	int i;

	for( i=0; i<ARRAYSIZE( buildings ); ++i )
	{
		if ( buildings[i] && ( buildings[i]->HasSapper() || buildings[i]->IsPlasmaDisabled() ) )
			return buildings[i];
	}

	const bool hasMetal = me->GetAmmoCount( TF_AMMO_METAL ) > 0;

	for( i=0; i<ARRAYSIZE( buildings ); ++i )
	{
		if ( buildings[i] && ( buildings[i]->IsBuilding() || ( hasMetal && IsBuildingDamaged( buildings[i] ) ) ) )
			return buildings[i];
	}

	if ( !hasMetal )
		return NULL;

	for( i=0; i<ARRAYSIZE( buildings ); ++i )
	{
		if ( buildings[i] && buildings[i]->GetUpgradeLevel() < buildings[i]->GetMaxUpgradeLevel() )
			return buildings[i];
	}

	if ( mySentry && !mySentry->IsAmmoFull() )
		return mySentry;

	return NULL;
}


//---------------------------------------------------------------------------------------------
void CTFBotEngineerBuilding::WorkOnBuilding( CTFBot *me, CObjectSentrygun *mySentry, CBaseObject *target )
{
	const float tooFarRange = 75.0f;

	Vector goal = target->GetAbsOrigin();
	bool isInPosition = me->IsDistanceBetweenLessThan( target, tooFarRange );

	if ( target == mySentry )
	{
		const Vector behind = -mySentry->BodyDirection2D();

		Vector rearSpot = goal + 55.0f * behind;
		if ( DropToGround( &rearSpot ) )
		{
			goal = rearSpot;
		}

		if ( !isInPosition )
		{
			m_walkBehindTimer.Start( 2.0f );
		}
		else if ( DotProduct( me->GetAbsOrigin() - mySentry->GetAbsOrigin(), behind ) < 0.0f && !m_walkBehindTimer.IsElapsed() )
		{
			isInPosition = false;
		}
	}

	if ( !isInPosition )
	{
		if ( m_repathTimer.IsElapsed() )
		{
			m_repathTimer.Start( RandomFloat( 1.0f, 2.0f ) );

			CTFBotPathCost cost( me, FASTEST_ROUTE );
			m_path.Compute( me, goal, cost );
		}

		m_path.Update( me );
		return;
	}

	CBaseCombatWeapon *wrench = me->Weapon_GetSlot( TF_WPN_TYPE_MELEE );
	if ( wrench )
	{
		me->Weapon_Switch( wrench );
	}

	me->StopLookingAroundForEnemies();
	me->GetBodyInterface()->AimHeadTowards( target->WorldSpaceCenter(), IBody::CRITICAL, 1.0f, NULL, "Work on my buildings" );

	me->PressCrouchButton();
	me->PressFireButton();
}


//---------------------------------------------------------------------------------------------
void CTFBotEngineerBuilding::GuardNest( CTFBot *me, CObjectSentrygun *mySentry )
{
	const CKnownEntity *threat = me->GetVisionInterface()->GetPrimaryKnownThreat();
	const bool isThreatVisible = threat && threat->IsVisibleRecently();
	const bool isInCombat = isThreatVisible || mySentry->GetTarget() != NULL;

	if ( isInCombat != m_wasInCombat )
	{
		m_wasInCombat = isInCombat;
		m_repathTimer.Invalidate();
	}

	if ( m_repathTimer.IsElapsed() )
	{
		Vector spot;
		bool hasSpot;

		if ( isInCombat )
		{
			const float combatRange = 200.0f;

			m_repathTimer.Start( 5.0f );
			hasSpot = FindSpotBehindSentry( me, mySentry, combatRange, combatRange, 0.0f, &spot ) ||
					  FindSpotBehindSentry( me, mySentry, combatRange, combatRange, 90.0f, &spot );
		}
		else
		{
			m_repathTimer.Start( RandomFloat( 2.0f, 4.0f ) );
			hasSpot = FindSpotBehindSentry( me, mySentry, 120.0f, 280.0f, 100.0f, &spot );
		}

		if ( hasSpot )
		{
			CTFBotPathCost cost( me, FASTEST_ROUTE );
			m_path.Compute( me, spot, cost );
		}
	}

	m_path.Update( me );

	if ( isThreatVisible )
	{
		me->EquipBestWeaponForThreat( threat );
	}
}


//---------------------------------------------------------------------------------------------
bool CTFBotEngineerBuilding::CheckIfSentryIsOutOfPosition( CTFBot *me ) const
{
	// Re-evaluate if MvM ever needs something more dynamic
	if ( TFGameRules()->IsPVEModeActive() )
		return false;

	CObjectSentrygun *mySentry = (CObjectSentrygun *)me->GetObjectOfType( OBJ_SENTRYGUN );

	if ( !mySentry )
	{
		return false;
	}

	// payload
	if ( TFGameRules()->GetGameType() == TF_GAMETYPE_ESCORT )
	{
		CTeamTrainWatcher *trainWatcher;

		if ( me->GetTeamNumber() == TF_TEAM_BLUE )
		{
			trainWatcher = TFGameRules()->GetPayloadToPush( me->GetTeamNumber() );
		}
		else
		{
			trainWatcher = TFGameRules()->GetPayloadToBlock( me->GetTeamNumber() );
		}

		if ( trainWatcher )
		{
			float sentryDistanceAlongPath;
			trainWatcher->ProjectPointOntoPath( mySentry->GetAbsOrigin(), NULL, &sentryDistanceAlongPath );

			const float behindTrainTolerance = SENTRY_MAX_RANGE;
			return ( trainWatcher->GetTrainDistanceAlongTrack() > sentryDistanceAlongPath + behindTrainTolerance );
		}
	}

	// control points
	const CTFBotArea sentryArea = me->GetAreaOf( mySentry );

	CTeamControlPoint *point = me->GetMyControlPoint();
	if ( point )
	{
		const CTFBotArea pointArea = me->GetPointArea( point );
		if ( sentryArea && pointArea )
		{
			if ( me->GetTravelDistance( sentryArea, pointArea, tf_bot_engineer_max_sentry_travel_distance_to_point.GetFloat() ) < 0 &&
				 me->GetTravelDistance( pointArea, sentryArea, tf_bot_engineer_max_sentry_travel_distance_to_point.GetFloat() ) < 0 )
			{
				return true;
			}
		}
	}

	return false;
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot >	CTFBotEngineerBuilding::Update( CTFBot *me, float interval )
{
	CObjectSentrygun *mySentry = (CObjectSentrygun *)me->GetObjectOfType( OBJ_SENTRYGUN );
	CObjectDispenser *myDispenser = (CObjectDispenser *)me->GetObjectOfType( OBJ_DISPENSER );
	CObjectTeleporter *myTeleportEntrance = (CObjectTeleporter *)me->GetObjectOfType( OBJ_TELEPORTER, MODE_TELEPORTER_ENTRANCE );
	CObjectTeleporter *myTeleportExit = (CObjectTeleporter *)me->GetObjectOfType( OBJ_TELEPORTER, MODE_TELEPORTER_EXIT );

	const bool isInDanger = IsEngineerInDanger( me );

	me->StartLookingAroundForEnemies();

	if ( me->m_Shared.IsCarryingObject() )
	{
		return SuspendFor( new CTFBotEngineerMoveBuilding( me->m_Shared.GetCarriedObject(), m_sentrySpot, m_sentryYaw ), "Putting down what I'm carrying" );
	}

	if ( m_sentryBuildHint != NULL && !m_sentryBuildHint->IsEnabled() )
	{
		m_sentryBuildHint = NULL;
	}

	// try to build a Sentry
	if ( !mySentry )
	{
		// react to nearby threats if our sentry is down
		const CKnownEntity *threat = me->GetVisionInterface()->GetPrimaryKnownThreat();
		if ( threat && threat->IsVisibleRecently() &&
			 me->IsLineOfFireClear( threat->GetEntity()->EyePosition() ) )
		{
			me->EquipBestWeaponForThreat( threat );
		}

		if ( isInDanger )
		{
			return Continue();
		}

		if ( m_sentryTriesLeft <= 0 )
		{
			if ( m_hasPreciseSentrySpot )
			{
				me->m_lastEngineerBuildSpot = m_sentrySpot;
			}

			return ChangeTo( new CTFBotEngineerMoveToBuild, "Couldn't find a place to build" );
		}

		--m_sentryTriesLeft;
		me->m_engineerNestObjective = vec3_origin;

		if ( m_sentryBuildHint != NULL )
		{
			return SuspendFor( new CTFBotEngineerBuildSentryGun( m_sentryBuildHint ), "Building a Sentry at a hint location" );
		}

		if ( m_hasPreciseSentrySpot )
		{
			return SuspendFor( new CTFBotEngineerBuildSentryGun( m_sentrySpot, m_sentryYaw ), "Building a Sentry on my build spot" );
		}

		return SuspendFor( new CTFBotEngineerBuildSentryGun( m_sentrySpot ), "Building a Sentry" );
	}

	m_sentrySpot = mySentry->GetAbsOrigin();
	m_sentryYaw = mySentry->GetAbsAngles().y;
	m_hasPreciseSentrySpot = true;
	m_sentryTriesLeft = MaxPlacementAttempts;

	// take our nest along when the objective moves
	if ( m_sentryBuildHint == NULL || !m_sentryBuildHint->IsSticky() )
	{
		if ( m_territoryRangeTimer.IsElapsed() )
		{
			m_territoryRangeTimer.Start( RandomFloat( 1.0f, 2.0f ) );

			const bool isNearObjective = ( m_sentrySpot - GetBestEngineerObjectiveOrigin( me ) ).IsLengthLessThan( SENTRY_MAX_RANGE );
			m_isSentryOutOfPosition = !isNearObjective && ( IsEngineerNestOutOfPosition( me, m_sentrySpot ) || CheckIfSentryIsOutOfPosition( me ) );
		}

		const float quietTime = 4.0f;
		if ( m_isSentryOutOfPosition && !isInDanger && m_relocateTimer.IsElapsed() && mySentry->GetTimeSinceLastFired() > quietTime )
		{
			// if we built here because of a hint, disable that hint so we don't use it and rebuild here again
			if ( m_sentryBuildHint != NULL )
			{
				inputdata_t dummy;
				m_sentryBuildHint->InputDisable( dummy );

				m_sentryBuildHint = NULL;
			}

			return ChangeTo( new CTFBotEngineerMoveToBuild( true ), "Need to move my gear closer to the point!" );
		}
	}

	if ( m_entranceTimer.IsElapsed() )
	{
		m_entranceTimer.Start( 5.0f );

		Vector entranceSpot;
		if ( !isInDanger && ShouldCarryTeleportEntrance( me, &entranceSpot ) )
		{
			m_entranceTimer.Start( 60.0f );
			return SuspendFor( new CTFBotEngineerMoveBuilding( myTeleportEntrance, entranceSpot, 0.0f ), "Moving my Teleporter Entrance closer to our spawn" );
		}
	}

	// @TODO: Flag hint-built entities for a larger range
	const float maxSeparation = 500.0f;
	const float maxExitSeparation = 1000.0f;
	CBaseObject *stray = NULL;
	if ( myDispenser && ( m_sentrySpot - myDispenser->GetAbsOrigin() ).IsLengthGreaterThan( maxSeparation ) )
	{
		stray = myDispenser;
	}
	else if ( myDispenser && myTeleportExit && m_sentryBuildHint == NULL && ( m_sentrySpot - myTeleportExit->GetAbsOrigin() ).IsLengthGreaterThan( maxExitSeparation ) )
	{
		stray = myTeleportExit;
	}

	if ( stray && !isInDanger && !IsSentryInTrouble( mySentry ) && !mySentry->IsBuilding() )
	{
		if ( ( m_sentrySpot - stray->GetAbsOrigin() ).IsLengthGreaterThan( tf_bot_engineer_max_carry_range.GetFloat() ) || ( m_strayTimer.HasStarted() && !m_strayTimer.IsElapsed() ) )
		{
			stray->DetonateObject();
			return Continue();
		}

		m_strayTimer.Start( 90.0f );
		return SuspendFor( new CTFBotEngineerMoveBuilding( stray, m_sentrySpot, m_sentryYaw ), "Fetching a building that's too far from my Sentry" );
	}

	const bool canStartBuilding = !isInDanger && !m_isSentryOutOfPosition && !mySentry->IsBuilding() && !IsSentryInTrouble( mySentry );

	if ( myDispenser )
	{
		m_dispenserRetryTimer.Start( 10.0f );
	}
	else if ( canStartBuilding && m_dispenserRetryTimer.IsElapsed() && ( !TFGameRules()->IsInTraining() || myTeleportExit ) )
	{
		return SuspendFor( new CTFBotEngineerBuildDispenser, "Building a Dispenser" );
	}

	// try to build a Teleporter Exit
	if ( myTeleportExit )
	{
		// don't rebuild immediately after building is destroyed
		m_teleportExitRetryTimer.Start( 15.0f );
	}
	else if ( canStartBuilding && myTeleportEntrance && m_teleportExitRetryTimer.IsElapsed() && ( TFGameRules()->IsInTraining() || myDispenser ) )
	{
		if ( m_sentryBuildHint != NULL )
		{
			// if there are teleporter exit hints, find the closest one to our sentry and use it
			CUtlVector< CBaseEntity * > hintVector;
			CTFBotHintTeleporterExit *hint = NULL;
			while( ( hint = (CTFBotHintTeleporterExit *)gEntList.FindEntityByClassname( hint, "bot_hint_teleporter_exit" ) ) != NULL )
			{
				if ( hint->IsEnabled() && hint->InSameTeam( me ) )
				{
					hintVector.AddToTail( hint );
				}
			}

			if ( hintVector.Count() > 0 )
			{
				CUtlVector< CTFBotArea > hintAreaVector;
				CUtlVector< float > travelVector;
				FOR_EACH_VEC( hintVector, i )
				{
					hintAreaVector.AddToTail( me->GetAreaAt( hintVector[i]->GetAbsOrigin(), 500.0f ) );
				}
				me->GetTravelDistances( me->GetAreaOf( mySentry ), hintAreaVector, tf_bot_engineer_exit_near_sentry_range.GetFloat(), me->GetLocomotionInterface()->GetStepHeight(), me->GetLocomotionInterface()->GetDeathDropHeight(), &travelVector );

				CBaseEntity *closeHint = NULL;
				float closeTravelRange = FLT_MAX;
				FOR_EACH_VEC( travelVector, i )
				{
					if ( travelVector[i] >= 0.0f && travelVector[i] < closeTravelRange )
					{
						closeTravelRange = travelVector[i];
						closeHint = hintVector[i];
					}
				}

				if ( closeHint )
				{
					return SuspendFor( new CTFBotEngineerBuildTeleportExit( closeHint->GetAbsOrigin(), closeHint->GetAbsAngles().y ), "Building teleporter exit at nearby hint" );
				}
			}
		}

		return SuspendFor( new CTFBotEngineerBuildTeleportExit, "Building teleporter exit" );
	}

	const int lowMetal = 5;
	CBaseObject *workTarget = SelectWorkTarget( me );
	const bool isSapped = workTarget && ( workTarget->HasSapper() || workTarget->IsPlasmaDisabled() );

	if ( me->GetAmmoCount( TF_AMMO_METAL ) < lowMetal && !isInDanger && !isSapped && m_getAmmoTimer.IsElapsed() )
	{
		m_getAmmoTimer.Start( 1.0f );

		if ( CTFBotGetAmmo::IsPossible( me ) )
		{
			return SuspendFor( new CTFBotGetAmmo, "Out of metal" );
		}
	}

	// everything is built - maintain them
	UpgradeAndMaintainBuildings( me );

	return Continue();
}


//---------------------------------------------------------------------------------------------
void CTFBotEngineerBuilding::OnEnd( CTFBot *me, Action< CTFBot > *nextAction )
{
	me->StartLookingAroundForEnemies();
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot > CTFBotEngineerBuilding::OnResume( CTFBot *me, Action< CTFBot > *interruptingAction )
{
	m_path.Invalidate();
	m_repathTimer.Invalidate();

	const float retryInterval = 5.0f;
	if ( m_dispenserRetryTimer.GetRemainingTime() < retryInterval )
	{
		m_dispenserRetryTimer.Start( retryInterval );
	}
	if ( m_teleportExitRetryTimer.GetRemainingTime() < retryInterval )
	{
		m_teleportExitRetryTimer.Start( retryInterval );
	}

	return Continue();
}


//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotEngineerBuilding::OnTerritoryLost( CTFBot *me, int territoryID )
{
	return TryContinue();
}


//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotEngineerBuilding::OnTerritoryCaptured( CTFBot *me, int territoryID )
{
	return TryContinue();
}
