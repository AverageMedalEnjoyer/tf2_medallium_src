// Lifetime and time budget.

#include "cbase.h"
#include "dynamesh/dynamesh_internal.h"
#include "doors.h"
#include "BasePropDoor.h"
#include "func_break.h"
#include "gamemovement.h"
#include "gamerules.h"
#include "movevars_shared.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

ConVar dynamesh( "dynamesh", "1", FCVAR_NONE, "Bots find their way with a mesh that builds itself. 0 removes it." );
ConVar dynamesh_scan_ms( "dynamesh_scan_ms", "4.0", FCVAR_NONE, "The most time a tick the mesh may use while it's finding out what the map looks like, in milliseconds. Uses less when the game can't keep up.", true, 0.05f, true, 50.0f );
ConVar dynamesh_route_ms( "dynamesh_route_ms", "1.5", FCVAR_NONE, "The most time a tick the bots may use to find their way on the mesh, in milliseconds.", true, 0.05f, true, 50.0f );
ConVar dynamesh_update_ms( "dynamesh_update_ms", "0.4", FCVAR_NONE, "The most time a tick the mesh may use after that, in milliseconds.", true, 0.05f, true, 50.0f );

CDynamesh g_Dynamesh;

static IDynameshHost s_DefaultHost;

// health
static const float kScratch = 20.0f;

static const double kMostAtOnce = 0.008;
static const double kShareOfRest = 0.5;		// of what the rest of the server leaves
static const double kSmooth = 0.05;

static const float kShoveMass = 200.0f;
static const float kShoveSize = 128.0f;

bool IDynameshHost::IsBot( CBasePlayer *pPlayer )
{
	return ( pPlayer->GetFlags() & FL_FAKECLIENT ) != 0;
}

bool IDynameshHost::CanOpen( CBaseEntity *pEntity )
{
	CBasePropDoor *pPropDoor = dynamic_cast< CBasePropDoor * >( pEntity );
	if ( pPropDoor )
		return !pPropDoor->IsDoorLocked() && !pPropDoor->IsDoorOpen() && !pPropDoor->HasSpawnFlags( SF_DOOR_IGNORE_USE );

	CBaseDoor *pDoor = dynamic_cast< CBaseDoor * >( pEntity );
	if ( !pDoor || pDoor->m_bLocked || pDoor->m_toggle_state == TS_AT_TOP || !pDoor->HasSpawnFlags( SF_DOOR_PUSE | SF_DOOR_PTOUCH ) )
		return false;

	// lying flat = lift or hatch
	const Vector vecSize = pDoor->CollisionProp()->OBBSize();
	return vecSize.z > MIN( vecSize.x, vecSize.y );
}

bool IDynameshHost::CanShove( CBaseEntity *pEntity )
{
	IPhysicsObject *pBody = pEntity->VPhysicsGetObject();
	if ( pEntity->GetMoveType() != MOVETYPE_VPHYSICS || !pBody || pBody->IsHinged() )
		return false;
	return pBody->IsMoveable() ? pBody->GetMass() <= kShoveMass : CBasePlayer::CanPickupObject( pEntity, kShoveMass, kShoveSize );
}

bool IDynameshHost::HoldsUp( CBaseEntity *pEntity )
{
	IPhysicsObject *pBody = pEntity->VPhysicsGetObject();
	if ( pEntity->GetMoveType() != MOVETYPE_VPHYSICS || !pBody || !pBody->IsMoveable() || pBody->IsHinged() )
		return true;

	Vector vecSpeed, vecMins, vecMaxs;
	pBody->GetVelocity( &vecSpeed, NULL );
	pEntity->CollisionProp()->WorldSpaceAABB( &vecMins, &vecMaxs );
	const Vector vecSize = vecMaxs - vecMins;
	return vecSpeed.LengthSqr() < Square( 20.0f ) && vecSize.z < 3.0f * MIN( vecSize.x, vecSize.y );
}

bool IDynameshHost::GivesWay( CBaseEntity *pEntity )
{
	CBreakable *pBreakable = dynamic_cast< CBreakable * >( pEntity );
	if ( !pBreakable || !pBreakable->IsBreakable() )
		return false;
	if ( pBreakable->HasSpawnFlags( SF_BREAK_TOUCH ) && pBreakable->GetHealth() <= 1 )
		return true;

	const Vector vecSize = pBreakable->CollisionProp()->OBBSize();
	return pBreakable->HasSpawnFlags( SF_BREAK_PRESSURE ) && vecSize.z < MIN( vecSize.x, vecSize.y );
}

void IDynameshHost::GetMover( CBasePlayer *pBot, DynaMover_t &mover )
{
	const float flScale = pBot->GetGravity() ? pBot->GetGravity() : 1.0f;

	// slightly thinner so the bot doesn't have to be pixel perfect
	mover.m_flHalfWidth = VEC_HULL_MAX_SCALED( pBot ).x - 0.5f;
	mover.m_flHeight = VEC_HULL_MAX_SCALED( pBot ).z;
	mover.m_flDuckHeight = VEC_DUCK_HULL_MAX_SCALED( pBot ).z;
	mover.m_flDuckLift = mover.m_flHeight - mover.m_flDuckHeight;
	mover.m_flStep = pBot->m_Local.m_flStepSize;
	mover.m_flGravity = sv_gravity.GetFloat() * flScale;
	mover.m_flJump = GAMEMOVEMENT_JUMP_HEIGHT / flScale;
	mover.m_flSpeed = pBot->MaxSpeed();
	if ( mover.m_flSpeed < 100.0f )
		mover.m_flSpeed = 190.0f;		// frozen at round start
	mover.m_flFastest = mover.m_flSpeed;
	mover.m_flSafeDrop = Square( PLAYER_MAX_SAFE_FALL_SPEED ) / ( 2.0f * MAX( 1.0f, mover.m_flGravity ) ) - 8.0f;

	mover.m_flMostDrop = mover.m_flSafeDrop;
	const float flWas = pBot->m_Local.m_flFallVelocity;
	for ( int i = 1; i <= 8; i++ )
	{
		const float flDrop = mover.m_flSafeDrop * ( 1.0f + i * 0.125f );
		pBot->m_Local.m_flFallVelocity = sqrtf( 2.0f * mover.m_flGravity * ( flDrop + 8.0f ) );
		if ( g_pGameRules->FlPlayerFallDamage( pBot ) > kScratch )
			break;
		mover.m_flMostDrop = flDrop;
	}
	pBot->m_Local.m_flFallVelocity = flWas;
}

void Dynamesh_SetHost( IDynameshHost *pHost )
{
	g_Dynamesh.SetHost( pHost );
}

bool Dynamesh_IsActive( void )
{
	return g_Dynamesh.IsActive();
}

void Dynamesh_Rebuild( void )
{
	g_Dynamesh.Rebuild();
}

bool Dynamesh_IsComplete( void )
{
	return g_Dynamesh.IsComplete();
}

unsigned int Dynamesh_ShapeStamp( void )
{
	return g_Dynamesh.ShapeStamp();
}

bool Dynamesh_IsUpToDate( void )
{
	return g_Dynamesh.IsUpToDate();
}

void Dynamesh_MarkChanged( const Vector &vecMins, const Vector &vecMaxs )
{
	g_Dynamesh.MarkChanged( vecMins, vecMaxs );
}

bool Dynamesh_NearestGround( const Vector &vecPoint, float flMaxDistance, Vector &vecGround )
{
	const int iSquare = g_Dynamesh.NearestSquare( vecPoint, flMaxDistance );
	if ( iSquare < 0 )
		return false;
	vecGround = g_Dynamesh.GetSquare( iSquare ).Pos();
	return true;
}

bool Dynamesh_CanWalkStraight( const Vector &vecFrom, const Vector &vecTo )
{
	const int iSquare = g_Dynamesh.NearestSquare( vecFrom, 24.0f );
	return iSquare >= 0 && g_Dynamesh.CanWalkStraight( iSquare, vecFrom, vecTo );
}

bool Dynamesh_IsWindy( const Vector &vecPos )
{
	return g_Dynamesh.IsActive() && g_Dynamesh.WindAt( vecPos ) != NULL;
}

bool Dynamesh_IsWindSoon( const Vector &vecPos )
{
	const DynaWind_t *pWind = g_Dynamesh.IsActive() ? g_Dynamesh.WindAt( vecPos ) : NULL;
	return pWind && ( pWind->m_bOn || pWind->m_flBackAt > 0.0f );
}

bool Dynamesh_IsWindOn( const Vector &vecPos )
{
	const DynaWind_t *pWind = g_Dynamesh.IsActive() ? g_Dynamesh.WindAt( vecPos ) : NULL;
	return pWind && pWind->m_bOn;
}

bool Dynamesh_IsUpdraft( CBaseEntity *pTrigger )
{
	return g_Dynamesh.IsActive() && g_Dynamesh.IsUpdraft( pTrigger );
}

bool Dynamesh_IsBesideUpdraft( const Vector &vecMins, const Vector &vecMaxs )
{
	return g_Dynamesh.IsActive() && g_Dynamesh.IsBesideUpdraft( vecMins, vecMaxs );
}

bool Dynamesh_FindOpening( const Vector &vecFeet, Vector &vecOut )
{
	DynaStop_t stop;
	if ( !g_Dynamesh.IsActive() || !g_Dynamesh.FindOpening( vecFeet, -1, stop ) )
		return false;
	vecOut = stop.m_vecPos;
	return true;
}

bool Dynamesh_LeavesLadder( CBasePlayer *pPlayer, Vector &vecEnd )
{
	return g_Dynamesh.IsActive() && g_Dynamesh.LeavesLadder( pPlayer, vecEnd );
}

bool Dynamesh_FindDismount( CBasePlayer *pPlayer, Vector &vecOff, bool &bTop )
{
	return g_Dynamesh.IsActive() && g_Dynamesh.FindDismount( pPlayer, vecOff, bTop );
}

void Dynamesh_ListSwims( CUtlVector< DynaDrop_t > &swims )
{
	g_Dynamesh.ListSwims( swims );
}

void Dynamesh_ListDrops( CUtlVector< DynaDrop_t > &drops )
{
	g_Dynamesh.ListDrops( drops );
}

bool Dynamesh_FindFall( CBasePlayer *pBot, const Vector &vecGoal, float flMostHurt, DynaFall_t &fall )
{
	return g_Dynamesh.IsComplete() && g_Dynamesh.FindFall( pBot, vecGoal, flMostHurt, fall );
}

CDynamesh::CDynamesh() : CAutoGameSystemPerFrame( "CDynamesh" )
{
	m_pHost = &s_DefaultHost;
	m_bActive = m_bScanning = false;
	m_flNextCount = 0.0f;
	m_nBots = 0;
	m_flLeap = 0.0f;
	m_nEdges = 0;
	memset( &m_Mover, 0, sizeof( m_Mover ) );
	memset( m_pBlocks, 0, sizeof( m_pBlocks ) );
	memset( m_nHopCount, 0, sizeof( m_nHopCount ) );
	memset( m_nKind, 0, sizeof( m_nKind ) );
	m_iQueue = m_iAgain = m_iTracked = 0;
	m_nSeedLimit = 0;
	m_Later.RemoveAll();
	m_nLadderPasses = 0;
	m_bLaddersDue = m_bUrgent = m_bWindsDue = m_bSearchRuns = m_bSearchCalm = m_bSearchForAir = false;
	m_nLaddersOn = 0;
	m_iSearchStart = -1;
	m_flNextHurt = m_flNextWind = m_flNextWindLink = 0.0f;
	m_nWindStamp = 0;
	m_nShapeStamp = 0;
	m_pSearching = NULL;
	m_nSearch = 0;
	m_iSearchGoal = m_iSearchNearest = -1;
	m_flSearchNearest = 0.0f;
	m_vecSearchGoal.Init();
	memset( m_pNodes, 0, sizeof( m_pNodes ) );
	m_nNodePages = 0;
	m_flScanStarted = m_flScanCost = m_flTickCost = m_flWorstTick = m_flSearchCost = m_flThisSearch = 0.0;
	m_flScanTime = m_flWorstReset = 0.0f;
	m_flThinkStarted = m_flThinkDone = m_flOthersTake = m_flToSpare = 0.0;
	m_flBetweenTicks = 0.015;
	m_nSearches = m_nTraces = m_nExplored = m_nMovedOver = 0;
	m_bNewFirst = false;
}

CDynamesh::~CDynamesh()
{
}

void CDynamesh::SetHost( IDynameshHost *pHost )
{
	m_pHost = pHost ? pHost : &s_DefaultHost;
}

void CDynamesh::LevelShutdownPreEntity( void )
{
	Destroy();
	m_flNextCount = 0.0f;
}

void CDynamesh::Shutdown( void )
{
	Destroy();
}

void CDynamesh::ReadMover( CBasePlayer *pBot, DynaMover_t &mover )
{
	m_pHost->GetMover( pBot, mover );
}

// crouch jumps stay up longer
float CDynamesh::SpeedToLeap( float flFar, float flDown, bool bLegsUp ) const
{
	if ( bLegsUp )
		flDown += m_Mover.m_flDuckLift - 4.0f;
	const float flGravity = MAX( 1.0f, m_Mover.m_flGravity );
	const float flUp = 2.0f * flGravity * m_Mover.m_flJump;
	const float flTime = ( sqrtf( flUp ) + sqrtf( MAX( 0.0f, flUp + 2.0f * flGravity * flDown ) ) ) / flGravity;
	return flFar / MAX( 0.1f, flTime );
}

void CDynamesh::Create( CBasePlayer *pBot )
{
	Destroy();

	ReadMover( pBot, m_Mover );
	const float flUp = sqrtf( 2.0f * m_Mover.m_flJump / MAX( 1.0f, m_Mover.m_flGravity ) );
	m_flLeap = m_Mover.m_flSpeed * 0.85f * flUp * 2.0f;

	m_bActive = true;
	m_nShapeStamp = 0;
	m_flTickCost = m_flWorstTick = m_flSearchCost = 0.0;
	m_flWorstReset = 0.0f;
	m_nSearches = m_nTraces = m_nExplored = m_nMovedOver = 0;
	memset( m_nMade, 0, sizeof( m_nMade ) );
	memset( m_nMissed, 0, sizeof( m_nMissed ) );
	StartTracking();
	StartScan();
}

void CDynamesh::Destroy( void )
{
	if ( !m_bActive )
		return;

	StopTracking();
	PurgeSearch();
	PurgeGrid();
	m_Queue.Purge();
	m_Again.Purge();
	m_Seeds.Purge();
	m_iQueue = m_iAgain = 0;
	m_Later.Purge();
	m_LadderTurns.Purge();
	m_nLaddersOn = 0;
	m_bActive = m_bScanning = false;
}

void CDynamesh::Rebuild( void )
{
	Destroy();
	m_flNextCount = 0.0f;
}

// only while there are bots
void CDynamesh::CountBots( void )
{
	CBasePlayer *pFirst = NULL;
	m_nBots = 0;
	for ( int i = 1; i <= gpGlobals->maxClients; i++ )
	{
		CBasePlayer *pPlayer = UTIL_PlayerByIndex( i );
		if ( !pPlayer || !pPlayer->IsConnected() || pPlayer->IsHLTV() || pPlayer->IsReplay() || !m_pHost->IsBot( pPlayer ) )
			continue;

		m_nBots++;
		if ( !pPlayer->IsAlive() || pPlayer->IsObserver() )
			continue;
		if ( !pFirst )
			pFirst = pPlayer;

		// teleported or on something that moves
		if ( m_bActive && ( ( pPlayer->GetFlags() & FL_ONGROUND ) || pPlayer->GetWaterLevel() >= WL_Waist ) && NearestSquare( pPlayer->GetAbsOrigin(), 32.0f, 24.0f, 40.0f ) < 0 )
			Seed( pPlayer->GetAbsOrigin() );
	}

	if ( !m_nBots )
	{
		Destroy();
		return;
	}
	if ( !pFirst )
		return;

	// class or cvars changed
	if ( m_bActive )
	{
		DynaMover_t mover;
		ReadMover( pFirst, mover );
		if ( fabsf( mover.m_flJump - m_Mover.m_flJump ) > 1.0f || fabsf( mover.m_flHeight - m_Mover.m_flHeight ) > 1.0f
			|| fabsf( mover.m_flDuckHeight - m_Mover.m_flDuckHeight ) > 1.0f || fabsf( mover.m_flHalfWidth - m_Mover.m_flHalfWidth ) > 1.0f
			|| fabsf( mover.m_flStep - m_Mover.m_flStep ) > 1.0f || fabsf( mover.m_flGravity - m_Mover.m_flGravity ) > 10.0f )
			Create( pFirst );
	}
	else
	{
		Create( pFirst );
	}
}

// A slow frame runs several ticks to catch up. If they all took the full time, the next frame would be even slower.
double CDynamesh::TimeToScan( double flPassed, bool bRush )
{
	const double flMost = dynamesh_scan_ms.GetFloat() * ( bRush ? 0.0015 : 0.001 );
	const double flRest = MAX( 0.1, 1.0 - m_flOthersTake / MAX( m_flBetweenTicks, 0.001 ) );
	const double flShare = MIN( flMost / gpGlobals->interval_per_tick, flRest * kShareOfRest );
	m_flToSpare = MIN( m_flToSpare + flPassed * flShare, kMostAtOnce );
	return clamp( m_flToSpare, 0.0, flMost );
}

void CDynamesh::FrameUpdatePostEntityThink( void )
{
	if ( m_bActive )
		m_flOthersTake += ( Plat_FloatTime() - m_flThinkDone - m_flOthersTake ) * kSmooth;
}

void CDynamesh::FrameUpdatePreEntityThink( void )
{
	if ( !dynamesh.GetBool() )
	{
		Destroy();
		return;
	}

	if ( gpGlobals->curtime >= m_flNextCount || m_flNextCount > gpGlobals->curtime + 1.0f )
	{
		m_flNextCount = gpGlobals->curtime + 0.25f;
		CountBots();
	}
	if ( !m_bActive )
		return;

	VPROF_BUDGET( "CDynamesh::FrameUpdatePreEntityThink", "Dynamesh" );
	const double flStart = Plat_FloatTime();
	const double flPassed = clamp( flStart - m_flThinkStarted, 0.0, 0.1 );
	m_flThinkStarted = flStart;
	m_flBetweenTicks += ( flPassed - m_flBetweenTicks ) * kSmooth;
	const bool bScanning = m_bScanning;
	const bool bScanFirst = bScanning && m_pHost->IsBeforeStart();

	LookForMoves();
	LookForHurt();
	LookForWind();
	LookForLadders();
	LookForPerches();
	if ( !bScanFirst && ( m_pSearching || m_Asking.Count() ) )
		SearchSome( Plat_FloatTime() + dynamesh_route_ms.GetFloat() * 0.001 );
	const double flWorkFrom = Plat_FloatTime();
	DoSomeWork( flWorkFrom + ( bScanning ? TimeToScan( flPassed, bScanFirst ) : dynamesh_update_ms.GetFloat() * 0.001 ), bScanFirst );

	m_flThinkDone = Plat_FloatTime();
	if ( bScanning )
		m_flToSpare -= m_flThinkDone - flWorkFrom;
	const double flCost = ( m_flThinkDone - flStart ) * 1000.0;
	if ( bScanning )
		m_flScanCost += flCost;
	m_flTickCost += ( flCost - m_flTickCost ) * 0.02;
	if ( gpGlobals->curtime >= m_flWorstReset || m_flWorstReset > gpGlobals->curtime + 10.0f )
	{
		m_flWorstReset = gpGlobals->curtime + 5.0f;
		m_flWorstTick = 0.0;
	}
	m_flWorstTick = MAX( m_flWorstTick, flCost );
}

bool CDynamesh::DoSomeWork( double flUntil, bool bScanFirst )
{
	// routes first, but the scan gets a share
	const double flNow = Plat_FloatTime();
	if ( !bScanFirst && ( m_pSearching || m_Asking.Count() ) )
		SearchSome( flNow + ( flUntil - flNow ) * 0.6 );
	else if ( !bScanFirst && m_Reaching.Count() && m_Reaching[0]->Work( flNow + ( flUntil - flNow ) * 0.6 ) )
		m_Reaching.Remove( 0 );

	while ( Plat_FloatTime() < flUntil )
	{
		if ( !RecheckNext() && !ScanNext() )
		{
			if ( m_pSearching || m_Asking.Count() )
				SearchSome( flUntil );
			else if ( m_Reaching.Count() && m_Reaching[0]->Work( flUntil ) )
				m_Reaching.Remove( 0 );
			return false;
		}
	}
	return true;
}
