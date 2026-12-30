#include "cbase.h"
#include "nav_mesh/tf_nav_mesh.h"
#include "tf_player.h"
#include "tf_gamerules.h"
#include "tf_obj_sentrygun.h"
#include "tf_obj_dispenser.h"
#include "tf_weapon_builder.h"
#include "bot/tf_bot.h"
#include "bot/behavior/engineer/tf_bot_engineer_relocate.h"
#include "bot/behavior/engineer/tf_bot_engineer_building.h"
#include "bot/behavior/engineer/tf_bot_engineer_build_dispenser.h"
#include "bot/behavior/engineer/tf_bot_engineer_build_sentrygun.h"
#include "bot/behavior/engineer/tf_bot_engineer_build_teleport_exit.h"
#include "bot/behavior/engineer/tf_bot_engineer_move_to_build.h"
#include "bot/behavior/tf_bot_get_ammo.h"
#include "bot/map_entities/tf_bot_hint_sentrygun.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

extern ConVar tf_bot_teleport_build_surface_normal_limit;

const float DispenserNestRange = 420.0f;
const float SentryNestRange = 200.0f;
const float TeleportExitNestRange = 800.0f;


//---------------------------------------------------------------------------------------------
bool IsEngineerNestOutOfPosition( CTFBot *me, const Vector &nest )
{
	if ( TFGameRules()->IsInTraining() )
		return false;

	if ( TFGameRules()->IsMannVsMachineMode() )
	{
		const float maxBombRange = 2500.0f;

		Vector bombPos;
		bool isBombCarried;
		return FindActiveBomb( &bombPos, &isBombCarried ) && ( nest - bombPos ).IsLengthGreaterThan( maxBombRange );
	}

	if ( TFGameRules()->IsPVEModeActive() || TFGameRules()->State_Get() != GR_STATE_RND_RUNNING )
		return false;

	if ( TFGameRules()->GetGameType() != TF_GAMETYPE_ESCORT && !me->GetMyControlPoint() && !me->GetFlagCaptureZone() )
		return false;

	const Vector objective = GetBestEngineerObjectiveOrigin( me );
	if ( me->m_engineerNestObjective.IsZero() )
	{
		me->m_engineerNestObjective = objective;
	}

	const float sameObjectiveRange = 200.0f;
	if ( ( objective - me->m_engineerNestObjective ).IsLengthLessThan( sameObjectiveRange ) )
		return false;

	return ( nest - objective ).IsLengthGreaterThan( SENTRY_MAX_RANGE );
}


//---------------------------------------------------------------------------------------------
bool FindBetterTeleportEntranceSpot( CTFBot *me, Vector *spotOut )
{
	const float maxTravel = 900.0f;
	const float justSpawnedTime = 30.0f;

	CBaseObject *entrance = me->GetObjectOfType( OBJ_TELEPORTER, MODE_TELEPORTER_ENTRANCE );
	if ( !entrance || entrance->IsCarried() || TFGameRules()->IsPVEModeActive() || TFGameRules()->IsInTraining() )
		return false;

	entrance->UpdateLastKnownArea();
	CNavArea *entranceArea = entrance->GetLastKnownArea();
	if ( !entranceArea )
		return false;

	CUtlVector< CTFNavArea * > spawnVector;
	if ( me->GetSpawnArea() && gpGlobals->curtime - me->GetSpawnTime() < justSpawnedTime )
	{
		spawnVector.AddToTail( me->GetSpawnArea() );
	}
	else
	{
		spawnVector.AddVectorToTail( *TheTFNavMesh()->GetSpawnRoomExitAreas( me->GetTeamNumber() ) );
	}

	CTFNavArea *spawnArea = NULL;
	float bestRange = FLT_MAX;
	CTFBotPathCost cost( me, FASTEST_ROUTE );

	for( int i=0; i<spawnVector.Count(); ++i )
	{
		if ( NavAreaTravelDistance( spawnVector[i], entranceArea, cost, maxTravel ) >= 0.0f )
			return false;

		const float range = me->GetRangeTo( spawnVector[i]->GetCenter() );
		if ( range < bestRange )
		{
			bestRange = range;
			spawnArea = spawnVector[i];
		}
	}

	if ( !spawnArea )
		return false;

	const float stepHeight = me->GetLocomotionInterface()->GetStepHeight();
	CUtlVector< CNavArea * > nearbyVector;
	CollectSurroundingAreas( &nearbyVector, spawnArea, maxTravel, stepHeight, stepHeight );

	const float idealRange = 250.0f;
	float exitTravel = -1.0f;
	float bestScore = FLT_MAX;

	for( int i=0; i<nearbyVector.Count(); ++i )
	{
		CTFNavArea *area = (CTFNavArea *)nearbyVector[i];
		if ( area->HasAttributeTF( TF_NAV_SPAWN_ROOM_RED | TF_NAV_SPAWN_ROOM_BLUE ) || area->IsBlocked( me->GetTeamNumber() ) || me->IsInClosedSpawnRoom( area ) )
			continue;

		if ( exitTravel < 0.0f )
		{
			// they're sorted by how far they are
			exitTravel = area->GetCostSoFar();
		}

		const float score = fabs( area->GetCostSoFar() - exitTravel - idealRange );
		if ( score >= bestScore )
			continue;

		Vector normal;
		float z;
		const Vector spot = area->GetCenter();
		if ( !TheNavMesh->GetSimpleGroundHeight( spot + Vector( 0, 0, HalfHumanHeight ), &z, &normal ) || normal.z < tf_bot_teleport_build_surface_normal_limit.GetFloat() )
			continue;

		if ( !IsBuildingSpaceClear( me, OBJ_TELEPORTER, spot ) )
			continue;

		bestScore = score;
		*spotOut = spot;
	}

	return bestScore < FLT_MAX;
}


//---------------------------------------------------------------------------------------------
// Never worth running back to spawn for, only when it's right here
bool ShouldCarryTeleportEntrance( CTFBot *me, Vector *spotOut )
{
	const float maxRange = 1000.0f;

	CBaseObject *entrance = me->GetObjectOfType( OBJ_TELEPORTER, MODE_TELEPORTER_ENTRANCE );
	if ( !entrance || !me->IsRangeLessThan( entrance, maxRange ) )
		return false;

	return FindBetterTeleportEntranceSpot( me, spotOut );
}


//---------------------------------------------------------------------------------------------
CTFBotEngineerMoveBuilding::CTFBotEngineerMoveBuilding( CBaseObject *building, const Vector &nest, float nestYaw )
{
	m_building = building;
	m_nest = nest;
	m_nestYaw = nestYaw;
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot >	CTFBotEngineerMoveBuilding::OnStart( CTFBot *me, Action< CTFBot > *priorAction )
{
	m_isCarrying = false;
	m_hasSpot = false;
	m_spotTries = 0;
	m_giveUpTimer.Start( 60.0f );

	return Continue();
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot >	CTFBotEngineerMoveBuilding::Update( CTFBot *me, float interval )
{
	CBaseObject *carried = me->m_Shared.IsCarryingObject() ? me->m_Shared.GetCarriedObject() : NULL;

	if ( carried )
	{
		if ( !m_isCarrying )
		{
			m_isCarrying = true;
			m_building = carried;
			m_path.Invalidate();
			m_repathTimer.Invalidate();
			m_giveUpTimer.Start( 60.0f );
		}

		me->StartLookingAroundForEnemies();
		Place( me );
		return Continue();
	}

	if ( m_building == NULL )
	{
		return Done( "My building is gone" );
	}

	if ( m_isCarrying )
	{
		if ( m_building->GetType() == OBJ_SENTRYGUN )
		{
			me->m_lastEngineerBuildSpot = m_building->GetAbsOrigin();
			ClaimEngineerBuildSpot( me, m_building->GetAbsOrigin() );
		}

		return Done( "Moved my building" );
	}

	if ( m_giveUpTimer.IsElapsed() )
	{
		return Done( "Can't pick up my building" );
	}

	PickUp( me );
	return Continue();
}


//---------------------------------------------------------------------------------------------
void CTFBotEngineerMoveBuilding::MoveTo( CTFBot *me, const Vector &goal, RouteType routeType )
{
	if ( m_repathTimer.IsElapsed() )
	{
		m_repathTimer.Start( RandomFloat( 1.0f, 2.0f ) );

		CTFBotPathCost cost( me, routeType );
		m_path.Compute( me, goal, cost );
	}

	m_path.Update( me );
}


//---------------------------------------------------------------------------------------------
void CTFBotEngineerMoveBuilding::PickUp( CTFBot *me )
{
	const float reachRange = 85.0f;

	if ( me->IsRangeGreaterThan( m_building, reachRange ) )
	{
		me->StartLookingAroundForEnemies();

		const CKnownEntity *threat = me->GetVisionInterface()->GetPrimaryKnownThreat();
		if ( threat && threat->IsVisibleRecently() )
		{
			me->EquipBestWeaponForThreat( threat );
		}

		MoveTo( me, m_building->GetAbsOrigin(), FASTEST_ROUTE );
		return;
	}

	me->StopLookingAroundForEnemies();
	me->GetBodyInterface()->AimHeadTowards( m_building->WorldSpaceCenter(), IBody::CRITICAL, 0.5f, NULL, "Picking up my building" );

	const bool isBusy = m_building->IsBuilding() || m_building->IsUpgrading() || m_building->HasSapper() || m_building->IsPlasmaDisabled() ||
						m_building->GetUpgradeLevel() != m_building->GetHighestUpgradeLevel();
	if ( isBusy )
	{
		CBaseCombatWeapon *wrench = me->Weapon_GetSlot( TF_WPN_TYPE_MELEE );
		if ( wrench )
		{
			me->Weapon_Switch( wrench );
		}
		me->PressCrouchButton();
		me->PressFireButton();
		return;
	}

	if ( m_building->GetType() == OBJ_SENTRYGUN && static_cast< CObjectSentrygun * >( m_building.Get() )->GetTimeSinceLastFired() < 1.5f )
		return;

	if ( me->GetBodyInterface()->IsHeadAimingOnTarget() && m_pickUpTimer.IsElapsed() )
	{
		m_pickUpTimer.Start( 0.5f );
		me->TryToPickupBuilding();
	}
}


//---------------------------------------------------------------------------------------------
bool CTFBotEngineerMoveBuilding::SelectSpot( CTFBot *me )
{
	Vector forward;
	AngleVectors( QAngle( 0, m_nestYaw, 0 ), &forward );
	m_spotYaw = m_nestYaw;

	if ( m_building->GetType() == OBJ_DISPENSER )
		return SelectDispenserSpot( me, m_nest, -forward, &m_spot );

	if ( m_building->GetType() == OBJ_TELEPORTER && m_building->GetObjectMode() == MODE_TELEPORTER_EXIT )
		return SelectTeleportExitSpot( me, m_nest, m_nestYaw, m_nest, &m_spot, &m_spotYaw );

	if ( m_spotTries == 0 )
	{
		m_spot = m_nest;
		return DropToGround( &m_spot );
	}

	const int maxTries = 24;
	for( int i=0; i<maxTries; ++i )
	{
		Vector dir;
		AngleVectors( QAngle( 0, RandomFloat( -180.0f, 180.0f ), 0 ), &dir );

		m_spot = m_nest + RandomFloat( 30.0f, 60.0f + 40.0f * m_spotTries ) * dir;
		if ( DropToGround( &m_spot ) && fabs( m_spot.z - m_nest.z ) < HalfHumanHeight && IsBuildingSpaceClear( me, m_building->GetType(), m_spot ) )
			return true;
	}

	return false;
}


//---------------------------------------------------------------------------------------------
void CTFBotEngineerMoveBuilding::Place( CTFBot *me )
{
	const int maxSpotTries = 4;
	if ( m_giveUpTimer.IsElapsed() || m_spotTries > maxSpotTries )
	{
		// anywhere is better than carrying it around forever
		CTFWeaponBuilder *toolbox = dynamic_cast< CTFWeaponBuilder * >( me->GetActiveTFWeapon() );
		if ( toolbox && toolbox->IsValidPlacement() )
		{
			me->PressFireButton();
		}

		MoveTo( me, me->IsRangeLessThan( m_nest, 100.0f ) && me->GetSpawnArea() ? me->GetSpawnArea()->GetCenter() : m_nest, SAFEST_ROUTE );
		return;
	}

	if ( !m_hasSpot )
	{
		if ( !m_searchTimer.IsElapsed() )
			return;

		m_searchTimer.Start( 0.5f );
		m_placeTimer.Invalidate();
		m_repathTimer.Invalidate();
		m_hasSpot = SelectSpot( me );
		if ( !m_hasSpot )
		{
			++m_spotTries;
			return;
		}
	}

	bool isInPosition = IsInBlueprintRange( me, m_spot );
	Vector goal = m_spot;

	if ( m_building->GetType() == OBJ_SENTRYGUN && m_spotTries == 0 )
	{
		// it faces the way we do
		Vector forward;
		AngleVectors( QAngle( 0, m_spotYaw, 0 ), &forward );
		Vector standSpot = m_spot - EngineerBlueprintRange * forward;
		if ( DropToGround( &standSpot ) && fabs( standSpot.z - m_spot.z ) < HalfHumanHeight && IsBuildingSpaceClear( me, OBJ_SENTRYGUN, standSpot ) )
		{
			goal = standSpot;
			isInPosition = isInPosition && ( m_placeTimer.HasStarted() || ( goal - me->GetAbsOrigin() ).AsVector2D().IsLengthLessThan( 25.0f ) );
		}
	}

	if ( !isInPosition )
	{
		MoveTo( me, goal, SAFEST_ROUTE );
		return;
	}

	if ( !m_placeTimer.HasStarted() )
	{
		m_placeTimer.Start( 4.0f );
	}

	CTFWeaponBuilder *toolbox = HoldBlueprintOver( me, m_building->GetType(), m_building->GetObjectMode(), m_spot );
	if ( toolbox && toolbox->IsValidPlacement() )
	{
		const float angleTolerance = 50.0f;
		const bool isExit = m_building->GetType() == OBJ_TELEPORTER && m_building->GetObjectMode() == MODE_TELEPORTER_EXIT;

		if ( !isExit || fabs( AngleDiff( m_spotYaw, m_building->GetAbsAngles().y ) ) < angleTolerance )
		{
			me->PressFireButton();
		}
		else if ( m_rotateTimer.IsElapsed() )
		{
			m_rotateTimer.Start( 0.5f );
			m_building->RotateBuildAngles();
		}
	}
	else if ( m_placeTimer.IsElapsed() )
	{
		m_hasSpot = false;
		++m_spotTries;
	}
}


//---------------------------------------------------------------------------------------------
void CTFBotEngineerMoveBuilding::OnEnd( CTFBot *me, Action< CTFBot > *nextAction )
{
	me->StartLookingAroundForEnemies();
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot >	CTFBotEngineerMoveBuilding::OnResume( CTFBot *me, Action< CTFBot > *interruptingAction )
{
	m_giveUpTimer.Reset();
	m_placeTimer.Invalidate();
	m_path.Invalidate();
	m_repathTimer.Invalidate();

	return Continue();
}


//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotEngineerMoveBuilding::OnStuck( CTFBot *me )
{
	m_path.Invalidate();
	m_repathTimer.Invalidate();

	return TryContinue();
}


//---------------------------------------------------------------------------------------------
QueryResultType CTFBotEngineerMoveBuilding::ShouldHurry( const INextBot *me ) const
{
	return ANSWER_YES;
}


//---------------------------------------------------------------------------------------------
CTFBotEngineerRelocate::CTFBotEngineerRelocate( const Vector &nest, CTFBotHintSentrygun *sentryBuildHint )
{
	m_nest = nest;
	m_sentryBuildHint = sentryBuildHint;
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot >	CTFBotEngineerRelocate::OnStart( CTFBot *me, Action< CTFBot > *priorAction )
{
	m_nestYaw = m_sentryBuildHint != NULL ? m_sentryBuildHint->GetAbsAngles().y : ComputeSentryYaw( me, m_nest );
	m_sentryTriesLeft = 3;
	m_moveTriesLeft = 0;

	me->m_engineerNestSpot = m_nest;
	if ( !TFGameRules()->IsMannVsMachineMode() )
	{
		me->m_engineerNestObjective = GetBestEngineerObjectiveOrigin( me );
	}

	me->SpeakConceptIfAllowed( MP_CONCEPT_PLAYER_MOVEUP );

	return Continue();
}


//---------------------------------------------------------------------------------------------
bool CTFBotEngineerRelocate::IsMisplaced( CBaseObject *building, float maxRange ) const
{
	return building && ( building->IsCarried() || ( building->GetAbsOrigin() - m_nest ).IsLengthGreaterThan( maxRange ) );
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot >	CTFBotEngineerRelocate::Update( CTFBot *me, float interval )
{
	if ( m_objectiveTimer.IsElapsed() )
	{
		m_objectiveTimer.Start( 1.0f );

		if ( IsEngineerNestOutOfPosition( me, m_nest ) )
		{
			return ChangeTo( new CTFBotEngineerMoveToBuild( true ), "The objective moved again" );
		}
	}

	CBaseObject *misplaced = me->m_Shared.IsCarryingObject() ? me->m_Shared.GetCarriedObject() : NULL;

	if ( !misplaced )
	{
		CBaseObject *mySentry = me->GetObjectOfType( OBJ_SENTRYGUN );
		CBaseObject *myDispenser = me->GetObjectOfType( OBJ_DISPENSER );
		CBaseObject *myTeleportExit = me->GetObjectOfType( OBJ_TELEPORTER, MODE_TELEPORTER_EXIT );

		if ( IsMisplaced( myDispenser, DispenserNestRange ) )
		{
			misplaced = myDispenser;
		}
		else if ( IsMisplaced( mySentry, SentryNestRange ) )
		{
			misplaced = mySentry;
		}
		else if ( !mySentry && m_sentryTriesLeft > 0 )
		{
			if ( me->CanBuild( OBJ_SENTRYGUN ) == CB_CAN_BUILD || CTFBotGetAmmo::IsPossible( me ) )
			{
				--m_sentryTriesLeft;

				if ( m_sentryBuildHint != NULL )
				{
					return SuspendFor( new CTFBotEngineerBuildSentryGun( m_sentryBuildHint ), "Lost my Sentry, building one at the new nest" );
				}
				return SuspendFor( new CTFBotEngineerBuildSentryGun( m_nest, m_nestYaw ), "Lost my Sentry, building one at the new nest" );
			}

			m_sentryTriesLeft = 0;
		}
		else if ( IsMisplaced( myTeleportExit, TeleportExitNestRange ) )
		{
			misplaced = myTeleportExit;
		}
	}

	if ( !misplaced )
	{
		me->m_engineerNestSpot = vec3_origin;

		if ( m_sentryBuildHint != NULL )
		{
			return ChangeTo( new CTFBotEngineerBuilding( m_sentryBuildHint ), "Moved my nest" );
		}
		return ChangeTo( new CTFBotEngineerBuilding( m_nest ), "Moved my nest" );
	}

	if ( misplaced != m_lastMoved )
	{
		m_lastMoved = misplaced;
		m_moveTriesLeft = 2;
	}

	if ( m_moveTriesLeft <= 0 )
	{
		misplaced->DetonateObject();
		return Continue();
	}
	--m_moveTriesLeft;

	return SuspendFor( new CTFBotEngineerMoveBuilding( misplaced, m_nest, m_nestYaw ), "Taking my building to the new nest" );
}
