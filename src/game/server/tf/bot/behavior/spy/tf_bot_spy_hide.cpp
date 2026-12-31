//========= Copyright Valve Corporation, All rights reserved. ============//
// tf_bot_spy_hide.cpp
// Move to a hiding spot
// Michael Booth, September 2011

#include "cbase.h"
#include "tf_player.h"
#include "bot/tf_bot.h"
#include "bot/behavior/spy/tf_bot_spy_hide.h"
#include "bot/behavior/spy/tf_bot_spy_lurk.h"
#include "bot/behavior/spy/tf_bot_spy_attack.h"


//---------------------------------------------------------------------------------------------
CTFBotSpyHide::CTFBotSpyHide( CTFPlayer *victim )
{
	m_initialVictim = victim;
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot >	CTFBotSpyHide::OnStart( CTFBot *me, Action< CTFBot > *priorAction )
{
	m_hasHidingSpot = false;
	m_findTimer.Invalidate();
	m_isAtGoal = false;

	const CTFBotArea myArea = me->GetArea();
	int enemyTeam = GetEnemyTeam( me->GetTeamNumber() );

	m_incursionThreshold = myArea ? myArea->GetIncursionDistance( enemyTeam ) : FLT_MAX;
	if ( m_incursionThreshold < 0.0f )
	{
		m_incursionThreshold = FLT_MAX;
	}

	m_talkTimer.Start( RandomFloat( 5.0f, 10.0f ) );

	return Continue();
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot >	CTFBotSpyHide::Update( CTFBot *me, float interval )
{
	if ( m_initialVictim != NULL && !me->GetVisionInterface()->IsIgnored( m_initialVictim ) )
	{
		return SuspendFor( new CTFBotSpyAttack( m_initialVictim ), "Going after our initial victim" );
	}

	// go after victims we've gotten behind
	const CKnownEntity *threat = me->GetVisionInterface()->GetPrimaryKnownThreat();
	if ( threat && threat->GetTimeSinceLastKnown() < 3.0f )
	{
		CTFPlayer *victim = ToTFPlayer( threat->GetEntity() );
		if ( victim )
		{
			const float attackRange = 750.0f;
			if ( me->IsRangeLessThan( victim, attackRange ) )
			{
				if ( !victim->IsLookingTowards( me ) || victim->IsFiringWeapon() )
				{
					return SuspendFor( new CTFBotSpyAttack( victim ), "Opportunistic attack or self defense!" );
				}
			}
		}
	}

	if ( m_talkTimer.IsElapsed() )
	{
		m_talkTimer.Start( RandomFloat( 5.0f, 10.0f ) );
		if ( TFGameRules()->IsMannVsMachineMode() && me->GetTeamNumber() == TF_TEAM_PVE_INVADERS )
		{
			me->EmitSound( "Spy.MVM_TeaseVictim" );
		}
		else
		{
			me->EmitSound( "Spy.TeaseVictim" );
		}
	}

	if ( m_isAtGoal )
	{
		// Quiet everyone! We are hiding now!
		const CTFBotArea myArea = me->GetArea();
		if ( myArea )
		{
			int enemyTeam = GetEnemyTeam( me->GetTeamNumber() );

	  		m_incursionThreshold = myArea->GetIncursionDistance( enemyTeam );
		}

		return SuspendFor( new CTFBotSpyLurk, "Reached hiding spot - lurking" );
	}

	if ( !m_hasHidingSpot && m_findTimer.IsElapsed() )
	{
		FindHidingSpot( me );
	}

	// move to our hiding spot
	m_path.Update( me );

	// path following may invalidate our hiding spot (OnMoveToFailure())
	if ( !m_hasHidingSpot )
	{
		return Continue();
	}

	if ( m_repathTimer.IsElapsed() )
	{
		m_repathTimer.Start( RandomFloat( 0.3f, 0.5f ) );

		CTFBotPathCost cost( me, SAFEST_ROUTE );
		m_path.Compute( me, m_hidingSpot, cost );
	}

	return Continue();
}


//---------------------------------------------------------------------------------------------
ActionResult< CTFBot > CTFBotSpyHide::OnResume( CTFBot *me, Action< CTFBot > *interruptingAction )
{
	m_hasHidingSpot = false;
	m_isAtGoal = false;
	m_initialVictim = NULL;

	return Continue();
}


//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotSpyHide::OnMoveToSuccess( CTFBot *me, const Path *path )
{
	m_isAtGoal = true;

	return TryContinue( RESULT_CRITICAL );
}


//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotSpyHide::OnMoveToFailure( CTFBot *me, const Path *path, MoveToFailureType reason )
{
	m_hasHidingSpot = false;
	m_isAtGoal = false;

	return TryContinue( RESULT_IMPORTANT );
}


//---------------------------------------------------------------------------------------------
QueryResultType CTFBotSpyHide::ShouldAttack( const INextBot *me, const CKnownEntity *them ) const
{
	return ANSWER_NO;
}

static int s_sortTeam = TEAM_ANY;

static int CompareIncursion( const CTFBotArea *a, const CTFBotArea *b )
{
	const float distanceA = ( *a )->GetIncursionDistance( s_sortTeam ), distanceB = ( *b )->GetIncursionDistance( s_sortTeam );
	return ( distanceA < distanceB ) ? -1 : ( distanceA > distanceB ) ? 1 : 0;
}


//---------------------------------------------------------------------------------------------
bool CTFBotSpyHide::FindHidingSpot( CTFBot *me )
{
	m_hasHidingSpot = false;

	const CTFBotArea myArea = me->GetArea();
	if ( !myArea )
	{
		return false;
	}

	// find a spot to hide
	const float maxRange = 3500.0f;
	CUtlVector< CTFBotAreaNearby > nearbyVector;
	me->CollectAreasAround( myArea, maxRange, 500.0f, 500.0f, &nearbyVector );

	const int enemyTeam = GetEnemyTeam( me->GetTeamNumber() );
	float maxIncursion = m_incursionThreshold + 1000.0f;

	// if we are standing in an area the defenders can't reach, don't limit
	if ( myArea->GetIncursionDistance( enemyTeam ) < 0.0f )
	{
		maxIncursion = 9999999;
	}

	CUtlVector< CTFBotArea > hideAreaVector;
	for( int i=0; i<nearbyVector.Count(); ++i )
	{
		const CTFBotArea &area = nearbyVector[i].m_area;
		if ( area->IsHarsh() || me->IsInClosedSpawnRoom( area ) )
		{
			continue;
		}

		// keep pushing inwards towards defender's spawn
		const float incursion = area->GetIncursionDistance( enemyTeam );
		if ( incursion >= 0.0f && incursion <= maxIncursion )
		{
			hideAreaVector.AddToTail( area );
		}
	}

	s_sortTeam = enemyTeam;
	hideAreaVector.Sort( CompareIncursion );

	const int maxTries = 40;
	for( int i=0; i<maxTries && hideAreaVector.Count() > 0; ++i )
	{
		// penetrate as far as we can
		const int which = RandomInt( 0, ( hideAreaVector.Count()-1 )/2 );
		if ( hideAreaVector[ which ]->FindHidingSpot( &m_hidingSpot ) )
		{
			m_hasHidingSpot = true;
			return true;
		}
	}
	return false;
}
