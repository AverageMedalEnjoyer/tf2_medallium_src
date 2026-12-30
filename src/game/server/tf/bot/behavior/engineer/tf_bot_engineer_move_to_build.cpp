//========= Copyright Valve Corporation, All rights reserved. ============//
// tf_bot_engineer_move_to_build.cpp
// Engineer moving into position to build
// Michael Booth, February 2009

#include "cbase.h"
#include "nav_mesh/tf_nav_mesh.h"
#include "tf_player.h"
#include "tf_gamerules.h"
#include "tf_obj_sentrygun.h"
#include "tf_weapon_builder.h"
#include "team_train_watcher.h"
#include "bot/tf_bot.h"
#include "bot/behavior/engineer/tf_bot_engineer_build.h"
#include "bot/behavior/engineer/tf_bot_engineer_move_to_build.h"
#include "bot/behavior/engineer/tf_bot_engineer_building.h"
#include "bot/behavior/engineer/tf_bot_engineer_relocate.h"
#include "bot/map_entities/tf_bot_hint_sentrygun.h"
#include "bot/behavior/tf_bot_get_ammo.h"
#include "bot/behavior/engineer/tf_bot_engineer_build_teleport_entrance.h"
#include "bot/behavior/tf_bot_mvm_defenders.h"
#include "trigger_area_capture.h"
#include "entity_capture_flag.h"
#include "func_capture_zone.h"
#include "func_respawnroom.h"

#include "raid/tf_raid_logic.h"


extern ConVar tf_bot_path_lookahead_range;
extern ConVar tf_bot_engineer_use_build_spots;

ConVar tf_bot_debug_sentry_placement( "tf_bot_debug_sentry_placement", "0", FCVAR_CHEAT );
//--------------------------------------------------------------------------------------------------------
static Vector s_pointCentroid;

int CompareRangeToPoint( CTFNavArea * const *area1, CTFNavArea * const *area2 )
{
	float d1 = ( (*area1)->GetCenter() - s_pointCentroid ).LengthSqr();
	float d2 = ( (*area2)->GetCenter() - s_pointCentroid ).LengthSqr();

	// reversed so farthest is sorted first in the vector
	if ( d1 < d2 )
		return 1;

	if ( d1 > d2 )
		return -1;

	return 0;
}


//---------------------------------------------------------------------------------------------
static bool IsNearFriendlySentry( CTFBot *me, const Vector &pos )
{
	const float minSentrySeparation = 300.0f;

	for( int i=0; i<IBaseObjectAutoList::AutoList().Count(); ++i )
	{
		CBaseObject *obj = static_cast< CBaseObject * >( IBaseObjectAutoList::AutoList()[i] );

		if ( obj->GetType() == OBJ_SENTRYGUN && obj->InSameTeam( me ) && !obj->IsPlacing() && obj->GetHealth() > 0 )
		{
			if ( ( pos - obj->GetAbsOrigin() ).IsLengthLessThan( minSentrySeparation ) )
				return true;
		}
	}

	return false;
}


//---------------------------------------------------------------------------------------------
void CTFBotEngineerMoveToBuild::CollectBuildAreas( CTFBot *me )
{
	// if we have a predesignated build area, we're done
	if ( me->GetHomeArea() )
		return;

	m_sentryAreaVector.RemoveAll();
	m_totalSurfaceArea = 0.0f;

	CUtlVector< CTFNavArea * > pointAreaVector;
	Vector pointCentroid = vec3_origin;
	float pointEnemyIncursion = 0.0f;
	int i;

	int myTeam = me->GetTeamNumber();
	int enemyTeam = ( myTeam == TF_TEAM_BLUE ) ? TF_TEAM_RED : TF_TEAM_BLUE;

	CCaptureZone *zone = me->GetFlagCaptureZone();
	if ( zone )
	{
		// NOTE: Not strictly the right thing - should defend location of our team's flag
		CTFNavArea *zoneArea = (CTFNavArea *)TheTFNavMesh()->GetNearestNavArea( zone->WorldSpaceCenter(), false, 500.0f, true );
		if ( zoneArea )
		{
			pointAreaVector.AddToTail( zoneArea );
			pointCentroid += zoneArea->GetCenter();
			pointEnemyIncursion += zoneArea->GetIncursionDistance( enemyTeam );
		}
	}
	else if ( TFGameRules()->GetGameType() == TF_GAMETYPE_ESCORT )
	{
		CTeamTrainWatcher *trainWatcher;

		if ( myTeam == TF_TEAM_BLUE )
		{
			trainWatcher = TFGameRules()->GetPayloadToPush( me->GetTeamNumber() );
		}
		else
		{
			trainWatcher = TFGameRules()->GetPayloadToBlock( me->GetTeamNumber() );
		}

		if ( trainWatcher )
		{
			Vector checkpointPos = ( myTeam == TF_TEAM_BLUE ) ? GetEngineerNestAnchor( me ) : trainWatcher->GetNextCheckpointPosition();

			CTFNavArea *checkpointArea = (CTFNavArea *)TheTFNavMesh()->GetNearestNavArea( checkpointPos, false, 500.0f, true );
			if ( checkpointArea )
			{
				pointAreaVector.AddToTail( checkpointArea );
				pointCentroid += checkpointArea->GetCenter();
				pointEnemyIncursion += checkpointArea->GetIncursionDistance( enemyTeam );
			}
		}
	}
	else
	{
		// collect all areas overlapping the point
		CTeamControlPoint *ctrlPoint = me->GetMyControlPoint();
		if ( !ctrlPoint )
			return;

		const CUtlVector< CTFNavArea * > *ctrlPointAreaVector = TheTFNavMesh()->GetControlPointAreas( ctrlPoint->GetPointIndex() );

		if ( ctrlPointAreaVector )
		{
			for( i=0; i<ctrlPointAreaVector->Count(); ++i )
			{
				CTFNavArea *area = ctrlPointAreaVector->Element(i);

				pointAreaVector.AddToTail( area );
				pointCentroid += area->GetCenter();
				pointEnemyIncursion += area->GetIncursionDistance( enemyTeam );
			}
		}
	}

	if ( pointAreaVector.Count() == 0 )
		return;

	pointCentroid /= pointAreaVector.Count();
	pointEnemyIncursion /= pointAreaVector.Count();


	// collect all areas that can see the point
	CUtlVector< CTFNavArea * > exposedAreaVector;
	for( i=0; i<pointAreaVector.Count(); ++i )
	{
		CTFAreaCollector collect;
		pointAreaVector[i]->ForAllPotentiallyVisibleAreas( collect );

		for( int j=0; j<collect.m_vector.Count(); ++j )
		{
			CTFNavArea *visibleArea = collect.m_vector[j];


			if ( visibleArea->GetIncursionDistance( myTeam ) < 0 || visibleArea->GetIncursionDistance( enemyTeam ) < 0 )
				continue;

			if ( TFGameRules()->IsInKothMode() )
			{
				// ignore areas the enemy can reach first
				if ( visibleArea->GetIncursionDistance( myTeam ) >= visibleArea->GetIncursionDistance( enemyTeam ) )
					continue;
			}

// incursion flow is badly behaved at cap #1, stage #2 in dustbowl
// 			else
// 			{
// 				if ( pointEnemyIncursion > visibleArea->GetIncursionDistance( enemyTeam ) )
// 					continue;
// 			}

			if ( TFGameRules()->GetGameType() == TF_GAMETYPE_CP )
			{
				// don't build directly on the point
				if ( visibleArea->HasAttributeTF( TF_NAV_CONTROL_POINT ) )
					continue;

				// ignore areas below the point
				const float tooFarBelow = 150.0f;
				if ( visibleArea->GetCenter().z < pointCentroid.z - tooFarBelow )
					continue;

				// ignore areas too far from the point for the sentry gun to reach
				const float tolerance = 1.1f;
				if ( ( visibleArea->GetCenter() - pointCentroid ).IsLengthGreaterThan( SENTRY_MAX_RANGE * tolerance ) )
					continue;
			}

			// ignore areas that don't have clear line of FIRE (not sight)
			const float sentryEyeHeight = 60.0f;
			const float pointFlagHeight = 70.0f; // 100.0f;
			if ( !me->IsLineOfFireClear( visibleArea->GetCenter() + Vector( 0, 0, sentryEyeHeight ), pointCentroid + Vector( 0, 0, pointFlagHeight ) ) )
				continue;

			if ( !exposedAreaVector.HasElement( visibleArea ) )
				exposedAreaVector.AddToTail( visibleArea );
		}
	}

	// keep the farthest away areas
	const float keepRatio = 1.0f; // 0.5f;
	s_pointCentroid = pointCentroid;
	exposedAreaVector.Sort( CompareRangeToPoint );

	CUtlVector< CTFNavArea * > crowdedAreaVector;
	for( i=0; i<exposedAreaVector.Count() * keepRatio; ++i )
	{
		CTFNavArea *usableArea = exposedAreaVector[i];

		if ( IsNearFriendlySentry( me, usableArea->GetCenter() ) )
		{
			crowdedAreaVector.AddToTail( usableArea );
		}
		else
		{
			m_sentryAreaVector.AddToTail( usableArea );
		}
	}

	if ( m_sentryAreaVector.Count() == 0 )
	{
		m_sentryAreaVector.AddVectorToTail( crowdedAreaVector );
	}

	// calculate total surface area
	FOR_EACH_VEC( m_sentryAreaVector, it )
	{
		CTFNavArea *area = m_sentryAreaVector[ it ];

		m_totalSurfaceArea += area->GetSizeX() * area->GetSizeY();

		if ( tf_bot_debug_sentry_placement.GetBool() )
		{
			TheNavMesh->AddToSelectedSet( area );
		}
	}
}


//---------------------------------------------------------------------------------------------
bool FindActiveBomb( Vector *bombPos, bool *isCarried )
{
	for( int i=0; i<ICaptureFlagAutoList::AutoList().Count(); ++i )
	{
		CCaptureFlag *flag = static_cast< CCaptureFlag * >( ICaptureFlagAutoList::AutoList()[i] );

		if ( flag->IsStolen() )
		{
			CTFPlayer *carrier = ToTFPlayer( flag->GetOwnerEntity() );
			if ( !carrier || !carrier->IsAlive() )
				continue;

			*bombPos = carrier->WorldSpaceCenter();
			*isCarried = true;
		}
		else
		{
			*bombPos = flag->WorldSpaceCenter();
			*isCarried = false;
		}

		if ( !IsPointInsideInvaderSpawnRoom( *bombPos ) && !IsNavAreaInsideInvaderSpawnRoom( TheNavMesh->GetNearestNavArea( *bombPos ) ) )
			return true;
	}

	return false;
}


//---------------------------------------------------------------------------------------------
static CTFNavArea *SelectRandomAreaNear( CTFBot *me, const Vector &pos, float minRange, float maxRange )
{
	Vector dir;
	AngleVectors( QAngle( 0, RandomFloat( 0.0f, 360.0f ), 0 ), &dir );

	const float searchRange = 700.0f;
	CTFNavArea *area = (CTFNavArea *)TheNavMesh->GetNearestNavArea( pos + RandomFloat( minRange, maxRange ) * dir, false, searchRange );

	if ( IsNavAreaInsideInvaderSpawnRoom( area ) || IsPointInsideInvaderSpawnRoom( area->GetCenter() ) )
		return NULL;

	if ( !IsBuildingSpaceClear( me, OBJ_SENTRYGUN, area->GetCenter() ) )
		return NULL;

	return area;
}


//---------------------------------------------------------------------------------------------
static bool CanSentrySeeRoom( CTFBot *me, const Vector &pos, const Vector &roomMins, const Vector &roomMaxs )
{
	const Vector eye = pos + Vector( 0, 0, 60.0f );
	const float z = ( roomMins.z + roomMaxs.z ) / 2.0f + 20.0f;

	const Vector targets[] =
	{
		Vector( ( roomMins.x + roomMaxs.x ) / 2.0f, ( roomMins.y + roomMaxs.y ) / 2.0f, z ),
		Vector( roomMins.x, roomMins.y, z ),
		Vector( roomMaxs.x, roomMins.y, z ),
		Vector( roomMins.x, roomMaxs.y, z ),
		Vector( roomMaxs.x, roomMaxs.y, z )
	};

	for( int i=0; i<ARRAYSIZE( targets ); ++i )
	{
		trace_t tr;
		UTIL_TraceLine( eye, targets[i], MASK_SOLID_BRUSHONLY, me, COLLISION_GROUP_NONE, &tr );

		if ( tr.fraction > 0.85f )
			return true;
	}

	return false;
}


//---------------------------------------------------------------------------------------------
Vector CTFBotEngineerMoveToBuild::SelectMvMDefenderBuildLocation( CTFBot *me ) const
{
	Vector bombPos;
	bool isBombCarried;

	if ( ( m_isRelocating || !me->GetObjectOfType( OBJ_DISPENSER ) ) && FindActiveBomb( &bombPos, &isBombCarried ) )
	{
		const float minRange = isBombCarried ? 450.0f : 0.0f;
		const float maxRange = isBombCarried ? 850.0f : 400.0f;

		const int maxBombTries = 48;
		for( int i=0; i<maxBombTries; ++i )
		{
			CTFNavArea *area = SelectRandomAreaNear( me, bombPos, minRange, maxRange );

			if ( area )
				return area->GetCenter();
		}
	}

	CUtlVector< CBaseEntity * > roomVector;
	CBaseEntity *room = NULL;
	while( ( room = gEntList.FindEntityByClassname( room, "func_respawnroom" ) ) != NULL )
	{
		if ( room->GetTeamNumber() == TF_TEAM_PVE_INVADERS )
		{
			roomVector.AddToTail( room );
		}
	}

	const int maxRoomTries = ( roomVector.Count() > 0 ) ? 64 : 0;
	for( int i=0; i<maxRoomTries; ++i )
	{
		room = roomVector[ RandomInt( 0, roomVector.Count()-1 ) ];

		CTFNavArea *area = SelectRandomAreaNear( me, room->WorldSpaceCenter(), 420.0f, 1100.0f );
		if ( !area )
			continue;

		Vector mins, maxs;
		room->CollisionProp()->WorldSpaceAABB( &mins, &maxs );

		if ( CanSentrySeeRoom( me, area->GetCenter(), mins, maxs ) )
			return area->GetCenter();
	}

	if ( ICaptureZoneAutoList::AutoList().Count() > 0 )
	{
		CCaptureZone *hatch = static_cast< CCaptureZone * >( ICaptureZoneAutoList::AutoList()[0] );

		const int maxHatchTries = 48;
		for( int i=0; i<maxHatchTries; ++i )
		{
			CTFNavArea *area = SelectRandomAreaNear( me, hatch->WorldSpaceCenter(), 200.0f, 600.0f );
			if ( area )
				return area->GetCenter();
		}
	}

	return me->GetAbsOrigin();
}


//---------------------------------------------------------------------------------------------
/**
 * Doesn't recompute the potential areas, just reselected from the list
 */
void CTFBotEngineerMoveToBuild::SelectBuildLocation( CTFBot *me )
{
	m_path.Invalidate();

	m_sentryBuildHint = NULL;
	m_sentryBuildLocation = vec3_origin;
	m_hasBuildSpot = false;

	ReleaseEngineerBuildSpotClaims( me );

	// if we have a build spot, use it
	if ( me->GetHomeArea() )
	{
		m_sentryBuildLocation = me->GetHomeArea()->GetCenter();
		return;
	}

	if ( TFGameRules()->IsMannVsMachineMode() && me->GetTeamNumber() == TF_TEAM_PVE_DEFENDERS )
	{
		m_sentryBuildLocation = SelectMvMDefenderBuildLocation( me );
		return;
	}

	// carry on with the move we started before we died
	if ( !me->m_engineerNestSpot.IsZero() )
	{
		m_sentryBuildLocation = me->m_engineerNestSpot;
		me->m_engineerNestSpot = vec3_origin;

		if ( !IsEngineerNestOutOfPosition( me, m_sentryBuildLocation ) && IsBuildingSpaceClear( me, OBJ_SENTRYGUN, m_sentryBuildLocation ) )
		{
			m_hasBuildSpot = true;
			ClaimEngineerBuildSpot( me, m_sentryBuildLocation );
			return;
		}
	}

	// if we have a set of specific build locations, pick one of them
	CUtlVector< CTFBotHintSentrygun * > sentryHintVector;

	CTFBotHintSentrygun *sentryHint;
	for( sentryHint = static_cast< CTFBotHintSentrygun * >( gEntList.FindEntityByClassname( NULL, "bot_hint_sentrygun" ) );
		 sentryHint;
		 sentryHint = static_cast< CTFBotHintSentrygun * >( gEntList.FindEntityByClassname( sentryHint, "bot_hint_sentrygun" ) ) )
	{
		// clear the previous owner if it is us
		if ( sentryHint->GetPlayerOwner() == me )
		{
			sentryHint->SetPlayerOwner( NULL );
		}
		if ( sentryHint->IsAvailableForSelection( me ) )
		{
			sentryHintVector.AddToTail( sentryHint );
		}
	}

	if ( sentryHintVector.Count() > 0 )
	{
		CUtlVector< CTFBotHintSentrygun * > openHintVector;
		for( int i=0; i<sentryHintVector.Count(); ++i )
		{
			if ( !IsNearFriendlySentry( me, sentryHintVector[i]->GetAbsOrigin() ) )
			{
				openHintVector.AddToTail( sentryHintVector[i] );
			}
		}

		const CUtlVector< CTFBotHintSentrygun * > &hintVector = ( openHintVector.Count() > 0 ) ? openHintVector : sentryHintVector;
		int which = RandomInt( 0, hintVector.Count()-1 );

		m_sentryBuildHint = hintVector[ which ];
		m_sentryBuildHint->SetPlayerOwner( me );
		m_sentryBuildLocation = m_sentryBuildHint->GetAbsOrigin();

		return;
	}

	if ( tf_bot_engineer_use_build_spots.GetBool() )
	{
		if ( FindNearestUsableEngineerBuildSpot( me, GetEngineerNestAnchor( me ), &m_sentryBuildLocation ) )
		{
			m_hasBuildSpot = true;

			ClaimEngineerBuildSpot( me, m_sentryBuildLocation );
			return;
		}
	}

	// collect nav area candidates
	CollectBuildAreas( me );

	const int maxPointTries = ( m_sentryAreaVector.Count() > 0 ) ? 16 : 0;
	for( int i=0; i<maxPointTries; ++i )
	{
		// choose based on surface area to avoid biasing finely subdivided areas of the mesh
		float which = RandomFloat( 0.0f, m_totalSurfaceArea - 1.0f );
		float soFar = 0.0f;
		FOR_EACH_VEC( m_sentryAreaVector, sit )
		{
			CTFNavArea *area = m_sentryAreaVector[ sit ];

			soFar += area->GetSizeX() * area->GetSizeY();

			if ( which < soFar )
			{
				m_sentryBuildLocation = area->GetRandomPoint();
				break;
			}
		}

		if ( IsBuildingSpaceClear( me, OBJ_SENTRYGUN, m_sentryBuildLocation ) )
			return;
	}

	if ( !m_sentryBuildLocation.IsZero() )
		return;

	if ( !HushAsserts() )
	{
		Assert( !"Failed to find a build location" );
	}
	m_sentryBuildLocation = me->GetAbsOrigin();
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot >	CTFBotEngineerMoveToBuild::OnStart( CTFBot *me, Action< CTFBot > *priorAction )
{
	m_path.SetMinLookAheadDistance( me->GetDesiredPathLookAheadRange() );

#ifdef TF_RAID_MODE
	if ( TFGameRules()->IsRaidMode() )
	{
		if ( me->GetHomeArea() && TFGameRules()->GetRaidLogic() )
		{
			// try to pick a new area
			CTFNavArea *sentryArea = TFGameRules()->GetRaidLogic()->SelectRaidSentryArea();
			if ( sentryArea )
			{
				me->SetHomeArea( sentryArea );
			}
		}
	}
#endif // TF_RAID_MODE

	if ( !me->m_engineerNestSpot.IsZero() && me->GetObjectOfType( OBJ_SENTRYGUN ) )
	{
		// we died on the way there
		m_isRelocating = true;
	}

	SelectBuildLocation( me );

	return Continue();
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot >	CTFBotEngineerMoveToBuild::Update( CTFBot *me, float interval )
{
	if ( m_fallBackTimer.HasStarted() )
	{
		if ( m_fallBackTimer.IsElapsed() )
		{
			SelectBuildLocation( me );
			m_fallBackTimer.Invalidate();
		}
		else
		{
			// wait a moment while we decide where to build near fallback point
			return Continue();
		}
	}

	if ( m_isRelocating )
	{
		return ChangeTo( new CTFBotEngineerRelocate( m_sentryBuildLocation, m_sentryBuildHint ), "Taking my buildings with me" );
	}

	CBaseObject	*mySentry = me->GetObjectOfType( OBJ_SENTRYGUN );
	if ( mySentry )
	{
		// we already have a sentry from a previous life - continue what we were doing

		// if we used a sentry hint last time, reuse it
		CTFBotHintSentrygun *sentryHint;
		for( sentryHint = static_cast< CTFBotHintSentrygun * >( gEntList.FindEntityByClassname( NULL, "bot_hint_sentrygun" ) );
			 sentryHint;
			 sentryHint = static_cast< CTFBotHintSentrygun * >( gEntList.FindEntityByClassname( sentryHint, "bot_hint_sentrygun" ) ) )
		{
			if ( sentryHint->GetPlayerOwner() == me )
			{
				return ChangeTo( new CTFBotEngineerBuilding( sentryHint ), "Going back to my existing sentry nest and reusing a sentry hint" );
			}
		}

		return ChangeTo( new CTFBotEngineerBuilding, "Going back to my existing sentry nest" );
	}

	Vector entranceSpot;
	if ( m_entranceTimer.IsElapsed() )
	{
		m_entranceTimer.Start( 3.0f );

		if ( ShouldCarryTeleportEntrance( me, &entranceSpot ) )
		{
			m_entranceTimer.Start( 60.0f );
			return SuspendFor( new CTFBotEngineerMoveBuilding( me->GetObjectOfType( OBJ_TELEPORTER, MODE_TELEPORTER_ENTRANCE ), entranceSpot, 0.0f ), "Moving my Teleporter Entrance closer to our spawn" );
		}
	}

	// move to build position
	if ( m_repathTimer.IsElapsed() )
	{
		m_repathTimer.Start( RandomFloat( 1.0f, 2.0f ) );

		CTFBotPathCost cost( me, SAFEST_ROUTE );
		m_path.Compute( me, m_sentryBuildLocation, cost );
	}

	Vector forward;
	me->EyeVectors( &forward );
	forward.z = 0.0f;
	forward.NormalizeInPlace();

	Vector myBlueprintPosition = me->GetAbsOrigin() + 50.0f * forward;

	const float closeToHome = 25.0f;
	Vector toBuild = m_sentryBuildLocation - myBlueprintPosition;
	Vector toMe = m_sentryBuildLocation - me->GetAbsOrigin();

	if ( me->GetLocomotionInterface()->IsOnGround() )
	{
		// we need to wait until we're on the ground since the Build action assumes our position OnStart is where we are going to build
		if ( toMe.AsVector2D().IsLengthLessThan( closeToHome ) || toBuild.AsVector2D().IsLengthLessThan( closeToHome ) )
		{
			if ( m_sentryBuildHint != NULL )
			{
				return ChangeTo( new CTFBotEngineerBuilding( m_sentryBuildHint ), "Reached my precise build location" );
			}

			if ( PointInRespawnRoom( NULL, me->WorldSpaceCenter() ) )
			{
				m_fallBackTimer.Start( 1.0f );
				return Continue();
			}

			if ( m_hasBuildSpot )
			{
				return ChangeTo( new CTFBotEngineerBuilding( m_sentryBuildLocation ), "Reached my build spot" );
			}

			return ChangeTo( new CTFBotEngineerBuilding, "Reached my build location" );
		}
	}

	m_path.Update( me );

	return Continue();
}


//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotEngineerMoveToBuild::OnStuck( CTFBot *me )
{
//	SelectBuildLocation( me );
	return TryContinue();
}


//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotEngineerMoveToBuild::OnMoveToSuccess( CTFBot *me, const Path *path )
{
	return TryContinue();
}


//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotEngineerMoveToBuild::OnMoveToFailure( CTFBot *me, const Path *path, MoveToFailureType reason )
{
	if ( m_hasBuildSpot )
	{
		me->m_lastEngineerBuildSpot = m_sentryBuildLocation;
	}

	SelectBuildLocation( me );

	return TryContinue();
}


//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotEngineerMoveToBuild::OnTerritoryLost( CTFBot *me, int territoryID )
{
	// we have to wait a moment until contested point changes to select a new build spot
	m_fallBackTimer.Start( 0.2f );

	return TryContinue();
}

//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotEngineerMoveToBuild::OnTerritoryCaptured( CTFBot *me, int territoryID )
{
	// we have to wait a moment until contested point changes to select a new build spot
	m_fallBackTimer.Start( 0.2f );

	return TryContinue();
}
