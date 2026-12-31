//========= Copyright Valve Corporation, All rights reserved. ============//
// tf_bot_engineer_build_sentrygun.cpp
// Engineer building his Sentry gun
// Michael Booth, May 2010

#include "cbase.h"
#include "nav_mesh.h"
#include "nav_mesh/tf_nav_mesh.h"
#include "tf_player.h"
#include "tf_obj.h"
#include "tf_obj_sentrygun.h"
#include "tf_obj_dispenser.h"
#include "tf_gamerules.h"
#include "tf_weapon_builder.h"
#include "bot/tf_bot.h"
#include "bot/behavior/engineer/tf_bot_engineer_building.h"
#include "bot/behavior/engineer/tf_bot_engineer_move_to_build.h"
#include "bot/behavior/engineer/tf_bot_engineer_build_sentrygun.h"
#include "bot/behavior/tf_bot_get_ammo.h"
#include "bot/map_entities/tf_bot_hint_sentrygun.h"

extern ConVar tf_bot_path_lookahead_range;


//---------------------------------------------------------------------------------------------
CTFBotEngineerBuildSentryGun::CTFBotEngineerBuildSentryGun( CTFBotHintSentrygun *sentryBuildHint )
{
	m_sentryBuildHint = sentryBuildHint;
	m_sentryBuildLocation = sentryBuildHint->GetAbsOrigin();
	m_sentryYaw = sentryBuildHint->GetAbsAngles().y;
	m_hasPreciseSpot = true;
}


//---------------------------------------------------------------------------------------------
CTFBotEngineerBuildSentryGun::CTFBotEngineerBuildSentryGun( const Vector &sentryBuildSpot, float sentryYaw )
{
	m_sentryBuildHint = NULL;
	m_sentryBuildLocation = sentryBuildSpot;
	m_sentryYaw = sentryYaw;
	m_hasPreciseSpot = true;
}


//---------------------------------------------------------------------------------------------
CTFBotEngineerBuildSentryGun::CTFBotEngineerBuildSentryGun( const Vector &buildLocation )
{
	m_sentryBuildHint = NULL;
	m_sentryBuildLocation = buildLocation;
	m_sentryYaw = 0.0f;
	m_hasPreciseSpot = false;
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot >	CTFBotEngineerBuildSentryGun::OnStart( CTFBot *me, Action< CTFBot > *priorAction )
{
	m_giveUpTimer.Start( 45.0f );
	m_preciseSpotTimer.Invalidate();
	m_searchTimer.Invalidate();
	m_wanderWay = 1;
	m_needToAimSentry = true;

	m_standLocation = m_sentryBuildLocation;

	const bool isTrainingHint = m_sentryBuildHint != NULL && TFGameRules()->IsInTraining();

	if ( m_hasPreciseSpot && !isTrainingHint )
	{
		DropToGround( &m_sentryBuildLocation );

		// a Sentry turns all the way around, so any side with room to stand will do
		static const float turns[] = { 0.0f, 45.0f, -45.0f, 90.0f, -90.0f, 135.0f, -135.0f, 180.0f };
		const float yaw = m_sentryYaw;
		bool canStand = false;
		for( int i=0; i<( m_sentryBuildHint == NULL ? ARRAYSIZE( turns ) : 1 ) && !canStand; ++i )
		{
			m_sentryYaw = yaw + turns[i];
			canStand = FindStandLocation( me );
		}
		if ( !canStand )
		{
			GiveUpOnPreciseSpot();
		}
	}

	const float arriveRange = 10.0f;
	m_path.SetGoalTolerance( arriveRange );

	return Continue();
}


//---------------------------------------------------------------------------------------------
bool CTFBotEngineerBuildSentryGun::FindStandLocation( CTFBot *me )
{
	Vector forward;
	AngleVectors( QAngle( 0, m_sentryYaw, 0 ), &forward );
	m_standLocation = m_sentryBuildLocation - EngineerBlueprintRange * forward;

	const Vector waist( 0, 0, HalfHumanHeight );
	if ( !DropToGround( &m_standLocation ) ||
		 fabs( m_standLocation.z - m_sentryBuildLocation.z ) > HalfHumanHeight ||
		 !me->IsLineOfFireClear( m_standLocation + waist, m_sentryBuildLocation + waist ) )
	{
		return false;
	}

	trace_t tr;
	const Vector above( 0, 0, StepHeight );
	UTIL_TraceHull( m_standLocation + above, m_standLocation + above, VEC_HULL_MIN, VEC_DUCK_HULL_MAX, MASK_PLAYERSOLID, me, COLLISION_GROUP_PLAYER_MOVEMENT, &tr );
	return !tr.startsolid;
}


//---------------------------------------------------------------------------------------------
void CTFBotEngineerBuildSentryGun::GiveUpOnPreciseSpot( void )
{
	m_hasPreciseSpot = false;
	m_standLocation = m_sentryBuildLocation;
	m_path.Invalidate();
	m_repathTimer.Invalidate();
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot >	CTFBotEngineerBuildSentryGun::Update( CTFBot *me, float interval )
{
	if ( IsEngineerInDanger( me ) )
	{
		return Done( "Ouch! I'm under attack" );
	}

	CObjectSentrygun *mySentry = (CObjectSentrygun *)me->GetObjectOfType( OBJ_SENTRYGUN );
	if ( mySentry )
	{
		me->m_lastEngineerBuildSpot = mySentry->GetAbsOrigin();
		ClaimEngineerBuildSpot( me, mySentry->GetAbsOrigin() );

		return Done( "Sentry built" );
	}

	if ( m_giveUpTimer.IsElapsed() )
	{
		return Done( "Taking too long - giving up" );
	}

	// collect metal as we move to our build location
	if ( me->CanBuild( OBJ_SENTRYGUN ) == CB_NEED_RESOURCES && m_getAmmoTimer.IsElapsed() )
	{
		m_getAmmoTimer.Start( 1.0f );

		if ( CTFBotGetAmmo::IsPossible( me ) )
		{
			return SuspendFor( new CTFBotGetAmmo, "Need more metal to build my Sentry" );
		}
	}

	// various interruptions could mean we're away from our build location - move to it
	const float rangeToStand = me->GetDistanceBetween( m_standLocation );

	if ( m_hasPreciseSpot && rangeToStand < 100.0f )
	{
		if ( !m_preciseSpotTimer.HasStarted() )
		{
			m_preciseSpotTimer.Start( 6.0f );
		}
		else if ( m_preciseSpotTimer.IsElapsed() )
		{
			GiveUpOnPreciseSpot();
			return Continue();
		}

		me->PressCrouchButton();
	}

	if ( rangeToStand > 25.0f )
	{
		if ( m_repathTimer.IsElapsed() )
		{
			m_repathTimer.Start( RandomFloat( 1.0f, 2.0f ) );

			CTFBotPathCost cost( me, FASTEST_ROUTE );
			if ( !m_path.Compute( me, m_standLocation, cost ) && m_hasPreciseSpot )
			{
				GiveUpOnPreciseSpot();
				return Continue();
			}
		}

		m_path.Update( me );

		return Continue();
	}

	// we are at our build location
	if ( m_sentryBuildHint != NULL && TFGameRules()->IsInTraining() )
	{
		PlaceSentryOnTrainingHint( me );
	}
	else if ( m_hasPreciseSpot )
	{
		CTFWeaponBuilder *toolbox = HoldBlueprintOver( me, OBJ_SENTRYGUN, 0, m_sentryBuildLocation );
		if ( toolbox && toolbox->IsValidPlacement() )
		{
			me->PressFireButton();
		}
	}
	else
	{
		PlaceSentryNearby( me );
	}

	return Continue();
}


//---------------------------------------------------------------------------------------------
// CObjectSentrygun::Killed() only counts a training Sentry that is exactly on its hint
void CTFBotEngineerBuildSentryGun::PlaceSentryOnTrainingHint( CTFBot *me )
{
	if ( me->CanBuild( OBJ_SENTRYGUN ) != CB_CAN_BUILD )
		return;

	CObjectSentrygun *mySentry = (CObjectSentrygun *)CreateEntityByName( "obj_sentrygun" );
	if ( mySentry )
	{
		m_sentryBuildHint->IncrementUseCount();

		mySentry->SetAbsOrigin( m_sentryBuildHint->GetAbsOrigin() );
		mySentry->SetAbsAngles( QAngle( 0, m_sentryBuildHint->GetAbsAngles().y, 0 ) );
		mySentry->Spawn();

		mySentry->StartPlacement( me );
		mySentry->StartBuilding( me );
	}
}


//---------------------------------------------------------------------------------------------
void CTFBotEngineerBuildSentryGun::PlaceSentryNearby( CTFBot *me )
{
	CTFWeaponBuilder *builder = dynamic_cast< CTFWeaponBuilder * >( me->GetActiveTFWeapon() );
	if ( !builder || builder->GetType() != OBJ_SENTRYGUN || builder->m_hObjectBeingBuilt == NULL )
	{
		me->StartBuildingObjectOfType( OBJ_SENTRYGUN );
		return;
	}

	if ( m_needToAimSentry )
	{
		const CTFBotArea myArea = me->GetArea();
		if ( myArea )
		{
			CUtlVector< CTFBotArea > invasionVector;
			myArea->CollectEnemyInvasionAreas( me->GetTeamNumber(), &invasionVector );

			if ( invasionVector.Count() > 0 )
			{
				int which = RandomInt( 0, invasionVector.Count()-1 );
				me->GetBodyInterface()->AimHeadTowards( invasionVector[ which ]->GetCenter(), IBody::CRITICAL, 1.0f, NULL, "Sentry build orientation" );
				m_needToAimSentry = false;
			}
		}
	}

	if ( !me->GetBodyInterface()->IsHeadSteady() )
	{
		return;
	}

	if ( builder->IsValidPlacement() )
	{
		me->PressFireButton();
		return;
	}

	if ( m_searchTimer.IsElapsed() )
	{
		m_wanderWay = RandomInt( 0, 3 );
		m_needToAimSentry = true;
		m_searchTimer.Start( RandomFloat( 0.1f, 0.25f ) );
	}

	switch( m_wanderWay )
	{
	case 0:	me->PressForwardButton();	break;
	case 1:	me->PressBackwardButton();	break;
	case 2: me->PressRightButton();		break;
	case 3: me->PressLeftButton();		break;
	}
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot > CTFBotEngineerBuildSentryGun::OnResume( CTFBot *me, Action< CTFBot > *interruptingAction )
{
	m_giveUpTimer.Reset();
	m_preciseSpotTimer.Invalidate();

	m_path.Invalidate();
	m_repathTimer.Invalidate();

	return Continue();
}
