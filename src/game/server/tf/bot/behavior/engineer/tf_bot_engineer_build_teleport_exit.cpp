//========= Copyright Valve Corporation, All rights reserved. ============//
// tf_bot_engineer_build_teleport_exit.cpp
// Engineer building a teleport exit
// Michael Booth, May 2010

#include "cbase.h"
#include "nav_mesh.h"
#include "tf_player.h"
#include "tf_gamerules.h"
#include "tf_obj.h"
#include "tf_obj_sentrygun.h"
#include "tf_obj_dispenser.h"
#include "tf_weapon_builder.h"
#include "bot/tf_bot.h"
#include "bot/behavior/engineer/tf_bot_engineer_building.h"
#include "bot/behavior/engineer/tf_bot_engineer_build_teleport_exit.h"
#include "bot/behavior/tf_bot_get_ammo.h"

extern ConVar tf_bot_path_lookahead_range;


//---------------------------------------------------------------------------------------------
static bool IsInCorner( CTFBot *me, const Vector &spot, float *yawOut )
{
	const float traceHeight = 24.0f;
	const float traceRange = 150.0f;
	const float minWallRange = 40.0f;
	const float maxWallRange = 140.0f;

	static const Vector directions[4] =
	{
		Vector( 1, 0, 0 ),
		Vector( 0, 1, 0 ),
		Vector( -1, 0, 0 ),
		Vector( 0, -1, 0 )
	};

	const Vector start = spot + Vector( 0, 0, traceHeight );
	bool isWall[4];
	int i;

	for( i=0; i<4; ++i )
	{
		trace_t tr;
		UTIL_TraceLine( start, start + traceRange * directions[i], MASK_SOLID_BRUSHONLY, me, COLLISION_GROUP_NONE, &tr );

		const float wallRange = traceRange * tr.fraction;
		isWall[i] = tr.DidHit() && !tr.startsolid && wallRange >= minWallRange && wallRange <= maxWallRange;
	}

	for( i=0; i<4; ++i )
	{
		const int next = ( i + 1 ) % 4;
		if ( isWall[i] && isWall[next] )
		{
			*yawOut = UTIL_VecToYaw( -( directions[i] + directions[next] ) );
			return true;
		}
	}

	return false;
}


//---------------------------------------------------------------------------------------------
CTFBotEngineerBuildTeleportExit::CTFBotEngineerBuildTeleportExit( void )
{
	m_hasBuildLocation = false;
	m_buildLocation = vec3_origin;
	m_buildAngle = 0.0f;
}


//---------------------------------------------------------------------------------------------
CTFBotEngineerBuildTeleportExit::CTFBotEngineerBuildTeleportExit( const Vector &buildLocation, float buildAngle )
{
	m_hasBuildLocation = true;
	m_buildLocation = buildLocation;
	m_buildAngle = buildAngle;
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot >	CTFBotEngineerBuildTeleportExit::OnStart( CTFBot *me, Action< CTFBot > *priorAction )
{
	m_giveUpTimer.Start( 20.0f );
	m_path.Invalidate();

	if ( m_hasBuildLocation )
	{
		DropToGround( &m_buildLocation );
	}

	return Continue();
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot >	CTFBotEngineerBuildTeleportExit::Update( CTFBot *me, float interval )
{
	if ( IsEngineerInDanger( me ) )
	{
		return Done( "Ouch! I'm under attack" );
	}

	if ( me->GetObjectOfType( OBJ_TELEPORTER, MODE_TELEPORTER_EXIT ) )
	{
		// successfully built
		return Done( "Teleport exit built" );
	}

	CObjectSentrygun *mySentry = (CObjectSentrygun *)me->GetObjectOfType( OBJ_SENTRYGUN );
	if ( !mySentry )
	{
		return Done( "No Sentry" );
	}

	if ( IsSentryInTrouble( mySentry ) )
	{
		return Done( "Need to save my Sentry" );
	}

	CBaseObject *myDispenser = me->GetObjectOfType( OBJ_DISPENSER );
	if ( !myDispenser && !TFGameRules()->IsInTraining() )
	{
		return Done( "No Dispenser" );
	}

	if ( m_giveUpTimer.IsElapsed() )
	{
		return Done( "Taking too long - giving up" );
	}

	if ( me->CanBuild( OBJ_TELEPORTER, MODE_TELEPORTER_EXIT ) == CB_NEED_RESOURCES && m_getAmmoTimer.IsElapsed() )
	{
		m_getAmmoTimer.Start( 1.0f );

		if ( !CTFBotGetAmmo::IsPossible( me ) )
		{
			return Done( "No metal around to build a Teleporter Exit with" );
		}

		return SuspendFor( new CTFBotGetAmmo, "Need more metal to build my Teleporter Exit" );
	}

	if ( !m_hasBuildLocation )
	{
		if ( !m_searchTimer.IsElapsed() )
		{
			return Continue();
		}

		m_searchTimer.Start( 0.75f );

		if ( !SelectTeleportExitSpot( me, mySentry->GetAbsOrigin(), mySentry->GetAbsAngles().y, myDispenser ? myDispenser->GetAbsOrigin() : mySentry->GetAbsOrigin(), &m_buildLocation, &m_buildAngle ) )
		{
			return Done( "No room for a Teleporter Exit" );
		}

		m_hasBuildLocation = true;
		m_placeTimer.Invalidate();
		m_path.Invalidate();
		m_repathTimer.Invalidate();
	}

	if ( !IsInBlueprintRange( me, m_buildLocation ) )
	{
		if ( m_repathTimer.IsElapsed() )
		{
			m_repathTimer.Start( RandomFloat( 1.5f, 2.5f ) );

			CTFBotPathCost cost( me, FASTEST_ROUTE );
			if ( !m_path.Compute( me, m_buildLocation, cost ) )
			{
				m_hasBuildLocation = false;
				return Continue();
			}
		}

		m_path.Update( me );

		return Continue();
	}

	if ( !m_placeTimer.HasStarted() )
	{
		m_placeTimer.Start( 4.0f );
	}

	CTFWeaponBuilder *toolbox = HoldBlueprintOver( me, OBJ_TELEPORTER, MODE_TELEPORTER_EXIT, m_buildLocation );
	if ( toolbox && toolbox->IsValidPlacement() )
	{
		CBaseObject *blueprint = toolbox->m_hObjectBeingBuilt;
		const float angleTolerance = 50.0f;

		if ( fabs( AngleDiff( m_buildAngle, blueprint->GetAbsAngles().y ) ) < angleTolerance )
		{
			me->PressFireButton();
		}
		else if ( m_rotateTimer.IsElapsed() )
		{
			m_rotateTimer.Start( 0.5f );
			blueprint->RotateBuildAngles();
		}
	}
	else if ( m_placeTimer.IsElapsed() )
	{
		m_hasBuildLocation = false;
	}

	return Continue();
}


//---------------------------------------------------------------------------------------------
bool SelectTeleportExitSpot( CTFBot *me, const Vector &sentryOrigin, float sentryYaw, const Vector &nestCenter, Vector *spotOut, float *yawOut )
{
	const float minRange = 250.0f;
	const float maxRange = 450.0f;
	const float idealRange = RandomFloat( minRange, maxRange );
	const float minBehind = 80.0f;
	const float minSeparation = 90.0f;

	const float notCornerPenalty = 1000.0f;
	const float badPositionPenalty = 2000.0f;

	Vector behind;
	AngleVectors( QAngle( 0, sentryYaw + 180.0f, 0 ), &behind );

	const float stepHeight = me->GetLocomotionInterface()->GetStepHeight();
	CUtlVector< CNavArea * > nearbyVector;
	CollectSurroundingAreas( &nearbyVector, TheNavMesh->GetNearestNavArea( nestCenter ), maxRange + 50.0f, stepHeight, stepHeight );

	bool hasSpot = false;
	float bestScore = FLT_MAX;

	for( int i=0; i<nearbyVector.Count(); ++i )
	{
		const int samplesPerArea = 4;
		for( int s=0; s<samplesPerArea; ++s )
		{
			const Vector spot = nearbyVector[i]->GetRandomPoint();

			const float range = ( spot - nestCenter ).AsVector2D().Length();
			if ( range < minSeparation || range > maxRange )
				continue;

			if ( ( spot - sentryOrigin ).AsVector2D().IsLengthLessThan( minSeparation ) )
				continue;

			float score = fabs( range - idealRange );

			if ( range < minRange || DotProduct( spot - sentryOrigin, behind ) < minBehind )
			{
				score += badPositionPenalty;
			}

			float cornerYaw = 0.0f;
			const bool isCorner = IsInCorner( me, spot, &cornerYaw );
			if ( !isCorner )
			{
				score += notCornerPenalty;
			}

			if ( score >= bestScore || !IsBuildingSpaceClear( me, OBJ_TELEPORTER, spot ) )
				continue;

			hasSpot = true;
			bestScore = score;
			*spotOut = spot;

			*yawOut = isCorner ? cornerYaw : sentryYaw;
		}
	}

	return hasSpot;
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot >	CTFBotEngineerBuildTeleportExit::OnResume( CTFBot *me, Action< CTFBot > *interruptingAction )
{
	m_giveUpTimer.Reset();
	m_placeTimer.Invalidate();

	m_path.Invalidate();
	m_repathTimer.Invalidate();

	return Continue();
}


//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotEngineerBuildTeleportExit::OnStuck( CTFBot *me )
{
	m_path.Invalidate();
	m_repathTimer.Invalidate();

	return TryContinue();
}
