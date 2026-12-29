//========= Copyright Valve Corporation, All rights reserved. ============//
// tf_bot_engineer_build_dispenser.cpp
// Engineer building his Dispenser near his Sentry
// Michael Booth, May 2010

#include "cbase.h"
#include "nav_mesh.h"
#include "tf_player.h"
#include "tf_obj.h"
#include "tf_obj_sentrygun.h"
#include "tf_obj_dispenser.h"
#include "tf_gamerules.h"
#include "tf_weapon_builder.h"
#include "bot/tf_bot.h"
#include "bot/behavior/engineer/tf_bot_engineer_building.h"
#include "bot/behavior/engineer/tf_bot_engineer_build_dispenser.h"
#include "bot/behavior/tf_bot_get_ammo.h"


extern ConVar tf_bot_path_lookahead_range;


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot >	CTFBotEngineerBuildDispenser::OnStart( CTFBot *me, Action< CTFBot > *priorAction )
{
	m_hasBuildSpot = false;
	m_giveUpTimer.Start( 20.0f );

	return Continue();
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot >	CTFBotEngineerBuildDispenser::Update( CTFBot *me, float interval )
{
	if ( IsEngineerInDanger( me ) )
	{
		return Done( "Ouch! I'm under attack" );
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

	if ( me->GetObjectOfType( OBJ_DISPENSER ) )
	{
		return Done( "Dispenser built" );
	}

	if ( m_giveUpTimer.IsElapsed() )
	{
		return Done( "Taking too long - giving up" );
	}

	if ( me->CanBuild( OBJ_DISPENSER ) == CB_NEED_RESOURCES && m_getAmmoTimer.IsElapsed() )
	{
		m_getAmmoTimer.Start( 1.0f );

		if ( !CTFBotGetAmmo::IsPossible( me ) )
		{
			return Done( "No metal around to build a Dispenser with" );
		}

		return SuspendFor( new CTFBotGetAmmo, "Need more metal to build" );
	}

	if ( !m_hasBuildSpot )
	{
		if ( !m_searchTimer.IsElapsed() )
		{
			return Continue();
		}

		m_searchTimer.Start( 0.5f );

		if ( !SelectBuildSpot( me, mySentry ) )
		{
			return Done( "No room for a Dispenser" );
		}

		m_hasBuildSpot = true;
		m_placeTimer.Invalidate();
		m_path.Invalidate();
		m_repathTimer.Invalidate();
	}

	if ( !IsInBlueprintRange( me, m_buildSpot ) )
	{
		if ( m_repathTimer.IsElapsed() )
		{
			m_repathTimer.Start( RandomFloat( 1.0f, 2.0f ) );

			CTFBotPathCost cost( me, SAFEST_ROUTE );
			if ( !m_path.Compute( me, m_buildSpot, cost ) )
			{
				m_hasBuildSpot = false;
				return Continue();
			}
		}

		m_path.Update( me );

		return Continue();
	}

	CTFWeaponBuilder *toolbox = HoldBlueprintOver( me, OBJ_DISPENSER, 0, m_buildSpot );
	if ( toolbox && toolbox->IsValidPlacement() )
	{
		me->PressFireButton();
	}
	else if ( !m_placeTimer.HasStarted() )
	{
		m_placeTimer.Start( 3.0f );
	}
	else if ( m_placeTimer.IsElapsed() )
	{
		m_hasBuildSpot = false;
	}

	return Continue();
}


//---------------------------------------------------------------------------------------------
bool CTFBotEngineerBuildDispenser::SelectBuildSpot( CTFBot *me, CObjectSentrygun *mySentry )
{
	const float tooClose = 100.0f;
	const float minBehind = 150.0f;
	const float maxBehind = 300.0f;
	const float tooFar = maxBehind + 40.0f;
	const float idealBehind = RandomFloat( minBehind, maxBehind );

	const Vector sentryOrigin = mySentry->GetAbsOrigin();
	const Vector behind = -mySentry->BodyDirection2D();

	const float searchRange = 400.0f;
	const float stepHeight = me->GetLocomotionInterface()->GetStepHeight();
	CUtlVector< CNavArea * > nearbyVector;

	mySentry->UpdateLastKnownArea();
	CollectSurroundingAreas( &nearbyVector, mySentry->GetLastKnownArea(), searchRange, stepHeight, stepHeight );

	bool hasRearSpot = false;
	bool hasAnySpot = false;
	float bestRearScore = FLT_MAX;
	float bestBehindDistance = -FLT_MAX;

	for( int i=0; i<nearbyVector.Count(); ++i )
	{
		const int samplesPerArea = 8;
		for( int s=0; s<samplesPerArea; ++s )
		{
			const Vector spot = ( s == 0 ) ? nearbyVector[i]->GetCenter() : nearbyVector[i]->GetRandomPoint();

			Vector toSpot = spot - sentryOrigin;
			toSpot.z = 0.0f;

			const float range = toSpot.Length();
			if ( range < tooClose || range > tooFar )
				continue;

			const float behindDistance = DotProduct( toSpot, behind );
			const bool isRearSpot = behindDistance >= tooClose;

			float score = fabs( behindDistance - idealBehind );
			if ( behindDistance < minBehind )
			{
				score += 2.0f * ( minBehind - behindDistance );
			}

			if ( isRearSpot ? ( score >= bestRearScore ) : ( hasRearSpot || behindDistance <= bestBehindDistance ) )
				continue;

			if ( !IsBuildingSpaceClear( me, OBJ_DISPENSER, spot ) )
				continue;

			if ( isRearSpot )
			{
				hasRearSpot = true;
				bestRearScore = score;
				m_buildSpot = spot;
			}
			else
			{
				hasAnySpot = true;
				bestBehindDistance = behindDistance;
				m_buildSpot = spot;
			}
		}
	}

	return hasRearSpot || hasAnySpot;
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot > CTFBotEngineerBuildDispenser::OnResume( CTFBot *me, Action< CTFBot > *interruptingAction )
{
	m_giveUpTimer.Reset();
	m_placeTimer.Invalidate();

	m_path.Invalidate();
	m_repathTimer.Invalidate();

	return Continue();
}
