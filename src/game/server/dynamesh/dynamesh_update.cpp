// Checks a few entities per tick and redoes the squares around whatever changed.

#include "cbase.h"
#include "dynamesh/dynamesh_internal.h"
#include "triggers.h"
#include "gamerules.h"
#include "collisionutils.h"
#ifdef HL2_DLL
#include "func_ladder.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

// per entindex
enum
{
	KIND_UNKNOWN = 0,
	KIND_NEVER,			// never solid
	KIND_OPEN,			// not right now
	KIND_IN_THE_WAY,
	KIND_DOOR,			// bots can open it
	KIND_LOOSE,			// bots can push it
};

// ticks for a full round
static const int kTicksToLook = 8;

// units and degrees
static const float kMoved = 2.0f;
static const float kTurned = 3.0f;

// what floats bobs all the time
static const float kBobs = 8.0f;

static const float kFollowDelay = 0.25f;

// dps
static const float kDeadly = 200.0f;

// half counts if it takes a while to get out
static const float kDeadlyWide = 200.0f;

// as a fraction of bot speed. About to stop counts as off.
static const float kWindStrong = 0.9f;
static const float kInTheQueue = 96.0f;
static const float kTurnLasts = 1.5f;
static const float kLadderTurnLasts = 0.5f;
static const float kLadderGap = 90.0f;
static const float kOnLadder = 48.0f;
static const float kAtLadderEnd = 24.0f;
static const float kClimbs = 20.0f;
static const float kWindSoon = 1.5f;
static const float kWindLong = 384.0f;
static const float kWindHaste = 1.15f;
static const float kBesideWind = 40.0f;

static int Dyna_KindOf( CBaseEntity *pEntity, IDynameshHost *pHost )
{
	if ( !pEntity->IsSolid() )
		return KIND_OPEN;
	if ( !pEntity->ShouldCollide( COLLISION_GROUP_PLAYER_MOVEMENT, MASK_PLAYERSOLID ) )
		return KIND_OPEN;
	if ( !g_pGameRules->ShouldCollide( COLLISION_GROUP_PLAYER_MOVEMENT, pEntity->GetCollisionGroup() ) )
		return KIND_OPEN;
	if ( pHost->GivesWay( pEntity ) )
		return KIND_OPEN;
	return pHost->CanOpen( pEntity ) ? KIND_DOOR : pHost->CanShove( pEntity ) ? KIND_LOOSE : KIND_IN_THE_WAY;
}

bool CDynamesh::IsInTheWay( CBaseEntity *pEntity, bool bDoorsOpen )
{
	// static props
	if ( !pEntity || pEntity->IsWorld() )
		return true;

	unsigned char &nKind = m_nKind[pEntity->GetRefEHandle().GetEntryIndex()];
	if ( nKind == KIND_UNKNOWN )
		Track( pEntity );
	return nKind == KIND_IN_THE_WAY || ( ( nKind == KIND_DOOR || nKind == KIND_LOOSE ) && !bDoorsOpen );
}

bool CDynamesh::IsLoose( CBaseEntity *pEntity ) const
{
	return pEntity && !pEntity->IsWorld() && m_nKind[pEntity->GetRefEHandle().GetEntryIndex()] == KIND_LOOSE;
}

void CDynamesh::Track( CBaseEntity *pEntity )
{
	unsigned char &nKind = m_nKind[pEntity->GetRefEHandle().GetEntryIndex()];
	if ( nKind != KIND_UNKNOWN )
		return;

	// players and npcs move by themselves
	if ( pEntity->GetSolid() == SOLID_NONE || pEntity->IsWorld() || pEntity->IsPlayer() || pEntity->IsNPC() || pEntity->IsBaseCombatWeapon() )
	{
		nKind = KIND_NEVER;
		return;
	}

	DynaTracked_t &tracked = m_Tracked[m_Tracked.AddToTail()];
	tracked.m_hEntity = pEntity;
	tracked.m_vecOrigin = pEntity->CollisionProp()->GetCollisionOrigin();
	tracked.m_vecAngles = pEntity->CollisionProp()->GetCollisionAngles();
	pEntity->CollisionProp()->WorldSpaceAABB( &tracked.m_vecMins, &tracked.m_vecMaxs );
	tracked.m_nKind = nKind = Dyna_KindOf( pEntity, m_pHost );
	tracked.m_flNextLook = 0.0f;
	tracked.m_bMoved = false;
}

void CDynamesh::StartTracking( void )
{
	memset( m_nKind, KIND_UNKNOWN, sizeof( m_nKind ) );
	m_iTracked = 0;
	m_flNextHurt = m_flNextWind = m_flNextWindLink = m_flNextPerch = 0.0f;
	LookForHurt();

	for ( CBaseEntity *pEntity = gEntList.FirstEnt(); pEntity; pEntity = gEntList.NextEnt( pEntity ) )
	{
		Track( pEntity );
		AddWind( pEntity );
	}
	LookForWind();
	gEntList.AddListenerEntity( this );
}

void CDynamesh::StopTracking( void )
{
	gEntList.RemoveListenerEntity( this );
	m_Tracked.Purge();
	m_Hurt.Purge();
	m_Winds.Purge();
	m_Perches.Purge();
	m_ChangedBlocks.Purge();
}

void CDynamesh::OnEntitySpawned( CBaseEntity *pEntity )
{
	if ( !m_bActive || !pEntity )
		return;

	m_nKind[pEntity->GetRefEHandle().GetEntryIndex()] = KIND_UNKNOWN;
	const int nTracked = m_Tracked.Count();
	Track( pEntity );
	AddWind( pEntity );
	if ( m_Tracked.Count() > nTracked && m_Tracked.Tail().m_nKind != KIND_OPEN )
	{
		MarkChanged( m_Tracked.Tail().m_vecMins, m_Tracked.Tail().m_vecMaxs );
		m_Tracked.Tail().m_bMoved = true;
	}
}

void CDynamesh::OnEntityDeleted( CBaseEntity *pEntity )
{
	if ( !m_bActive || !pEntity )
		return;

	unsigned char &nKind = m_nKind[pEntity->GetRefEHandle().GetEntryIndex()];
	const bool bTracked = ( nKind >= KIND_OPEN );
	nKind = KIND_NEVER;
	if ( !bTracked )
		return;

	FOR_EACH_VEC( m_Tracked, i )
	{
		if ( m_Tracked[i].m_hEntity.Get() != pEntity )
			continue;
		if ( m_Tracked[i].m_nKind != KIND_OPEN )
			MarkChanged( m_Tracked[i].m_vecMins, m_Tracked[i].m_vecMaxs );
		m_Tracked.FastRemove( i );
		break;
	}
}

static bool Dyna_HasMoved( const DynaTracked_t &tracked, const Vector &vecOrigin, const QAngle &vecAngles )
{
	const Vector vecMoved = vecOrigin - tracked.m_vecOrigin;
	const float flTurned = MAX( MAX( fabsf( AngleDiff( vecAngles.x, tracked.m_vecAngles.x ) ), fabsf( AngleDiff( vecAngles.y, tracked.m_vecAngles.y ) ) ),
		fabsf( AngleDiff( vecAngles.z, tracked.m_vecAngles.z ) ) );
	if ( vecMoved.LengthSqr() < Square( kMoved ) && flTurned < kTurned )
		return false;
	if ( vecMoved.Length2D() >= kMoved || fabsf( vecMoved.z ) >= kBobs || flTurned >= kBobs )
		return true;

	const Vector vecMiddle = ( tracked.m_vecMins + tracked.m_vecMaxs ) * 0.5f;
	return !( enginetrace->GetPointContents( Vector( vecMiddle.x, vecMiddle.y, tracked.m_vecMins.z + 1.0f ) ) & MASK_WATER );
}

void CDynamesh::LookForMoves( void )
{
	const int nLook = MIN( m_Tracked.Count(), MAX( 8, m_Tracked.Count() / kTicksToLook + 1 ) );
	for ( int n = 0; n < nLook; n++ )
	{
		if ( m_iTracked >= m_Tracked.Count() )
			m_iTracked = 0;
		DynaTracked_t &tracked = m_Tracked[m_iTracked++];
		if ( gpGlobals->curtime < tracked.m_flNextLook )
			continue;

		CBaseEntity *pEntity = tracked.m_hEntity;
		if ( !pEntity )
			continue;

		const int nKind = Dyna_KindOf( pEntity, m_pHost );
		if ( nKind == KIND_OPEN && tracked.m_nKind == KIND_OPEN )
			continue;

		const Vector &vecOrigin = pEntity->CollisionProp()->GetCollisionOrigin();
		const QAngle &vecAngles = pEntity->CollisionProp()->GetCollisionAngles();
		if ( nKind == tracked.m_nKind && !Dyna_HasMoved( tracked, vecOrigin, vecAngles ) )
		{
			if ( tracked.m_bMoved && nKind == KIND_IN_THE_WAY )
				LookForLeapsTo( tracked.m_vecMins, tracked.m_vecMaxs );
			tracked.m_bMoved = false;
			continue;
		}

		if ( tracked.m_nKind != KIND_OPEN )
			MarkChanged( tracked.m_vecMins, tracked.m_vecMaxs );

		tracked.m_vecOrigin = vecOrigin;
		tracked.m_vecAngles = vecAngles;
		pEntity->CollisionProp()->WorldSpaceAABB( &tracked.m_vecMins, &tracked.m_vecMaxs );
		tracked.m_flNextLook = gpGlobals->curtime + kFollowDelay;
		tracked.m_bMoved = true;
		m_nKind[pEntity->GetRefEHandle().GetEntryIndex()] = tracked.m_nKind = nKind;

		if ( nKind != KIND_OPEN )
			MarkChanged( tracked.m_vecMins, tracked.m_vecMaxs );
	}
}

bool CDynamesh::IsNearDoor( const Vector &vecPos ) const
{
	const float flReach = DYNAMESH_SQUARE_SIZE * 2.0f;
	for ( int i = 0; i < m_Tracked.Count(); i++ )
	{
		const DynaTracked_t &tracked = m_Tracked[i];
		if ( tracked.m_nKind != KIND_DOOR && tracked.m_nKind != KIND_LOOSE )
			continue;
		if ( vecPos.x < tracked.m_vecMins.x - flReach || vecPos.x > tracked.m_vecMaxs.x + flReach )
			continue;
		if ( vecPos.y < tracked.m_vecMins.y - flReach || vecPos.y > tracked.m_vecMaxs.y + flReach )
			continue;
		if ( vecPos.z < tracked.m_vecMins.z - flReach || vecPos.z > tracked.m_vecMaxs.z )
			continue;
		return true;
	}
	return false;
}

// trigger_hurt can be toggled
void CDynamesh::LookForHurt( void )
{
	if ( gpGlobals->curtime < m_flNextHurt )
		return;
	m_flNextHurt = gpGlobals->curtime + 1.0f;

	const CUtlVector< ITriggerHurtAutoList * > &all = ITriggerHurtAutoList::AutoList();
	int nHurt = 0;
	for ( int i = 0; i < all.Count(); i++ )
	{
		CTriggerHurt *pTrigger = static_cast< CTriggerHurt * >( all[i] );
		if ( pTrigger->m_bDisabled || pTrigger->m_flDamage <= 0.0f || !( pTrigger->GetSpawnFlags() & ( SF_TRIGGER_ALLOW_CLIENTS | SF_TRIGGER_ALLOW_ALL ) ) )
			continue;

		DynaHurt_t hurt;
		hurt.m_hTrigger = pTrigger;
		pTrigger->CollisionProp()->WorldSpaceAABB( &hurt.m_vecMins, &hurt.m_vecMaxs );
		const float flWide = MIN( hurt.m_vecMaxs.x - hurt.m_vecMins.x, hurt.m_vecMaxs.y - hurt.m_vecMins.y );
		hurt.m_bDeadly = ( pTrigger->m_flDamage >= ( flWide > kDeadlyWide ? kDeadly * 0.5f : kDeadly ) && !pTrigger->m_hFilter.Get() );

		if ( nHurt < m_Hurt.Count() && m_Hurt[nHurt].m_hTrigger == hurt.m_hTrigger && m_Hurt[nHurt].m_bDeadly == hurt.m_bDeadly && m_Hurt[nHurt].m_vecMins.DistToSqr( hurt.m_vecMins ) < 1.0f )
		{
			nHurt++;
			continue;
		}

		// swap in, remove the rest below
		for ( int j = nHurt; j < m_Hurt.Count(); j++ )
			HurtChanged( m_Hurt[j] );
		m_Hurt.SetCountNonDestructively( nHurt );
		m_Hurt.AddToTail( hurt );
		HurtChanged( hurt );
		nHurt++;
	}
	while ( m_Hurt.Count() > nHurt )
	{
		HurtChanged( m_Hurt.Tail() );
		m_Hurt.RemoveMultipleFromTail( 1 );
	}
}

// and the ledges above it
void CDynamesh::HurtChanged( const DynaHurt_t &hurt )
{
	MarkChanged( hurt.m_vecMins, hurt.m_vecMaxs + Vector( 0, 0, m_Mover.m_flMostDrop ) );
}

// DYNA_SF_HURT, plus DYNA_SF_DEADLY if it kills
int CDynamesh::HurtAt( const Vector &vecPos ) const
{
	const float flHalf = m_Mover.m_flHalfWidth;
	return HurtIn( vecPos - Vector( flHalf, flHalf, 0 ), vecPos + Vector( flHalf, flHalf, m_Mover.m_flHeight ) );
}

int CDynamesh::HurtIn( const Vector &vecMins, const Vector &vecMaxs ) const
{
	int nFlags = 0;
	for ( int i = 0; i < m_Hurt.Count(); i++ )
	{
		if ( IsBoxIntersectingBox( vecMins, vecMaxs, m_Hurt[i].m_vecMins, m_Hurt[i].m_vecMaxs ) )
			nFlags |= m_Hurt[i].m_bDeadly ? ( DYNA_SF_HURT | DYNA_SF_DEADLY ) : DYNA_SF_HURT;
	}
	return nFlags;
}

// Only winds you can't walk against, or that lift you.
static bool Dyna_PushOf( CBaseEntity *pTrigger, Vector &vecPush )
{
	for ( datamap_t *pMap = pTrigger->GetDataDescMap(); pMap; pMap = pMap->baseMap )
	{
		for ( int i = 0; i < pMap->dataNumFields; i++ )
		{
			const typedescription_t &field = pMap->dataDesc[i];
			if ( field.fieldType != FIELD_VECTOR || !field.fieldName || V_strcmp( field.fieldName, "m_vecPushDir" ) )
				continue;
			VectorRotate( *(Vector *)( (char *)pTrigger + field.fieldOffset[TD_OFFSET_NORMAL] ), pTrigger->EntityToWorldTransform(), vecPush );
			vecPush *= pTrigger->m_flSpeed;
			return true;
		}
	}
	return false;
}

static void Dyna_WindBox( CBaseEntity *pTrigger, Vector &vecMins, Vector &vecMaxs )
{
	// touching doesn't count
	pTrigger->CollisionProp()->WorldSpaceAABB( &vecMins, &vecMaxs );
	vecMins += Vector( 1, 1, 1 );
	vecMaxs -= Vector( 1, 1, 1 );
}

void CDynamesh::AddWind( CBaseEntity *pEntity )
{
	if ( !FClassnameIs( pEntity, "trigger_push" ) || pEntity->HasSpawnFlags( SF_TRIG_PUSH_ONCE | SF_TRIGGER_DISALLOW_BOTS ) ||
		 !( pEntity->GetSpawnFlags() & ( SF_TRIGGER_ALLOW_CLIENTS | SF_TRIGGER_ALLOW_ALL ) ) || static_cast< CBaseTrigger * >( pEntity )->m_hFilter.Get() )
		return;

	DynaWind_t wind;
	if ( !Dyna_PushOf( pEntity, wind.m_vecPush ) )
		return;
	wind.m_bLifts = ( wind.m_vecPush.z > m_Mover.m_flGravity * 1.05f );
	if ( !wind.m_bLifts && wind.m_vecPush.Length2D() < m_Mover.m_flSpeed * kWindStrong )
		return;

	wind.m_hTrigger = pEntity;
	Dyna_WindBox( pEntity, wind.m_vecMins, wind.m_vecMaxs );
	Vector vecAlong = wind.m_vecPush;
	vecAlong.z = 0.0f;
	VectorNormalize( vecAlong );
	const Vector vecSize = wind.m_vecMaxs - wind.m_vecMins;
	wind.m_flLong = fabsf( vecAlong.x ) * vecSize.x + fabsf( vecAlong.y ) * vecSize.y;
	wind.m_flBackAt = wind.m_flTurn = 0.0f;
	memset( wind.m_flAsked, 0, sizeof( wind.m_flAsked ) );
	wind.m_bOn = false;
	wind.m_nCellsX = wind.m_nCellsY = 0;
	wind.m_bOnLadders = pEntity->HasSpawnFlags( SF_TRIG_PUSH_AFFECT_PLAYER_ON_LADDER );
	m_Winds.AddToTail( wind );
	WindMoved( wind.m_vecMins, wind.m_vecMaxs );
}

void CDynamesh::WindMoved( const Vector &vecMins, const Vector &vecMaxs )
{
	m_nWindStamp++;
	const int nX1 = ColumnOf( vecMaxs.x + DYNAMESH_SQUARE_SIZE ), nY1 = ColumnOf( vecMaxs.y + DYNAMESH_SQUARE_SIZE );
	for ( int nY = ColumnOf( vecMins.y - DYNAMESH_SQUARE_SIZE ); nY <= nY1; nY++ )
	{
		for ( int nX = ColumnOf( vecMins.x - DYNAMESH_SQUARE_SIZE ); nX <= nX1; nX++ )
		{
			for ( int i = FirstInColumn( nX, nY ); i >= 0; i = m_Squares[i].m_iNext )
				m_Squares[i].m_nFlags = ( m_Squares[i].m_nFlags & ~DYNA_SF_BLOWN ) | BlownAt( m_Squares[i].Pos() );
		}
	}
}

void CDynamesh::LookForWind( void )
{
	if ( !m_Winds.Count() || gpGlobals->curtime < m_flNextWind )
		return;
	m_flNextWind = gpGlobals->curtime + 0.1f;

	FOR_EACH_VEC_BACK( m_Winds, i )
	{
		DynaWind_t &wind = m_Winds[i];
		CBaseTrigger *pTrigger = static_cast< CBaseTrigger * >( wind.m_hTrigger.Get() );
		if ( !pTrigger )
		{
			const DynaWind_t gone = wind;
			m_Winds.Remove( i );
			UnlinkWind( gone );
			WindMoved( gone.m_vecMins, gone.m_vecMaxs );
			continue;
		}

		Vector vecMins, vecMaxs;
		Dyna_WindBox( pTrigger, vecMins, vecMaxs );
		if ( vecMins.DistToSqr( wind.m_vecMins ) > 1.0f || vecMaxs.DistToSqr( wind.m_vecMaxs ) > 1.0f )
		{
			UnlinkWind( wind );
			const Vector vecWasMins = wind.m_vecMins, vecWasMaxs = wind.m_vecMaxs;
			wind.m_vecMins = vecMins;
			wind.m_vecMaxs = vecMaxs;
			WindMoved( vecWasMins, vecWasMaxs );
			WindMoved( vecMins, vecMaxs );
			m_bWindsDue = true;
		}

		const float flOff = m_pHost->TimeOfInput( pTrigger, "Disable" );
		const bool bOn = !pTrigger->m_bDisabled && ( flOff < 0.0f || flOff > gpGlobals->curtime + kWindSoon );
		wind.m_flBackAt = bOn ? 0.0f : MAX( 0.0f, m_pHost->TimeOfInput( pTrigger, "Enable" ) );
		if ( bOn == wind.m_bOn )
			continue;

		wind.m_bOn = bOn;
		m_nWindStamp++;
		if ( !wind.m_bLifts )
			continue;
		if ( bOn )
		{
			m_bWindsDue = true;
			m_flNextWindLink = 0.0f;
		}
		else
		{
			UnlinkWind( wind );
		}
	}
}

// the active one, if they overlap
const DynaWind_t *CDynamesh::WindAt( const Vector &vecPos ) const
{
	const float flHalf = m_Mover.m_flHalfWidth;
	const Vector vecMins = vecPos - Vector( flHalf, flHalf, 0 );
	const Vector vecMaxs = vecPos + Vector( flHalf, flHalf, m_Mover.m_flHeight );
	const DynaWind_t *pWind = NULL;
	FOR_EACH_VEC( m_Winds, i )
	{
		if ( ( !pWind || ( m_Winds[i].m_bOn && !pWind->m_bOn ) ) && IsBoxIntersectingBox( vecMins, vecMaxs, m_Winds[i].m_vecMins, m_Winds[i].m_vecMaxs ) )
			pWind = &m_Winds[i];
	}
	return pWind;
}

int CDynamesh::BlownAt( const Vector &vecPos ) const
{
	return ( m_Winds.Count() && WindAt( vecPos ) ) ? DYNA_SF_BLOWN : 0;
}

bool CDynamesh::IsUpdraft( CBaseEntity *pTrigger ) const
{
	FOR_EACH_VEC( m_Winds, i )
	{
		if ( m_Winds[i].m_bLifts && m_Winds[i].m_hTrigger.Get() == pTrigger )
			return true;
	}
	return false;
}

bool CDynamesh::IsBesideUpdraft( const Vector &vecMins, const Vector &vecMaxs ) const
{
	const Vector vecAround( kBesideWind, kBesideWind, 0 );
	FOR_EACH_VEC( m_Winds, i )
	{
		const DynaWind_t &wind = m_Winds[i];
		if ( !wind.m_bOn || !wind.m_bLifts || !IsBoxIntersectingBox( vecMins - vecAround, vecMaxs + vecAround, wind.m_vecMins, wind.m_vecMaxs ) )
			continue;

		const Vector vecMiddle = ( vecMins + vecMaxs ) * 0.5f;
		const bool bIn = vecMiddle.x > wind.m_vecMins.x && vecMiddle.x < wind.m_vecMaxs.x && vecMiddle.y > wind.m_vecMins.y && vecMiddle.y < wind.m_vecMaxs.y;
		if ( !bIn && vecMins.z > wind.m_vecMins.z + m_Mover.m_flHeight )
			return true;
	}
	return false;
}

bool CDynamesh::IsAloft( const Vector &vecFeet ) const
{
	const DynaWind_t *pWind = WindAt( vecFeet );
	return pWind && pWind->m_bOn && pWind->m_bLifts;
}

// someone in there already or closer? One at a time.
bool CDynamesh::IsWindTaken( CBasePlayer *pBot, const Vector &vecTakeOff )
{
	DynaWind_t *pWind = const_cast< DynaWind_t * >( WindAt( vecTakeOff ) );
	const float flNow = gpGlobals->curtime;
	const bool bMine = pWind && pWind->m_hTurn.Get() == pBot && fabsf( flNow - pWind->m_flTurn ) < kTurnLasts;
	if ( pWind )
		pWind->m_flAsked[pBot->entindex()] = flNow;
	const Vector &vecMe = pBot->GetAbsOrigin();
	for ( int i = 1; pWind && i <= gpGlobals->maxClients; i++ )
	{
		CBasePlayer *pOther = UTIL_PlayerByIndex( i );
		if ( !pOther || pOther == pBot || !pOther->IsAlive() || pOther->IsObserver() || pOther->GetMoveType() == MOVETYPE_LADDER )
			continue;
		const Vector &vecThem = pOther->GetAbsOrigin();
		if ( !( pOther->GetFlags() & FL_ONGROUND ) )
		{
			if ( WindAt( vecThem ) == pWind )
			{
				pWind->m_hTurn = pOther;
				pWind->m_flTurn = flNow;
				return true;
			}
			continue;
		}
		if ( bMine || pWind->m_flAsked[i] == 0.0f || fabsf( flNow - pWind->m_flAsked[i] ) > kTurnLasts )
			continue;
		const float flApart = ( vecThem - vecTakeOff ).Length2D();
		if ( flApart < kInTheQueue && flApart < ( vecMe - vecTakeOff ).Length2D() - 1.0f && fabsf( vecThem.z - vecMe.z ) < 40.0f )
			return true;
	}
	if ( !pWind )
		return false;

	CBasePlayer *pTurn = ToBasePlayer( pWind->m_hTurn.Get() );
	if ( pTurn && pTurn != pBot && pTurn->IsAlive() && fabsf( flNow - pWind->m_flTurn ) < kTurnLasts )
		return true;
	pWind->m_hTurn = pBot;
	pWind->m_flTurn = flNow;
	return false;
}

// same for ladders, coming from this end
bool CDynamesh::IsLadderTaken( CBasePlayer *pBot, const Vector &vecOn, const Vector &vecOff )
{
	const float flNow = gpGlobals->curtime;
	const bool bDown = vecOn.z > vecOff.z;
	for ( int i = 1; i <= gpGlobals->maxClients; i++ )
	{
		CBasePlayer *pOther = UTIL_PlayerByIndex( i );
		if ( !pOther || pOther == pBot || !pOther->IsAlive() || pOther->IsObserver() || pOther->GetMoveType() != MOVETYPE_LADDER )
			continue;
		const Vector &vecThem = pOther->GetAbsOrigin();
		if ( CalcDistanceToLineSegment( vecThem, vecOn, vecOff ) > kOnLadder )
			continue;
		const float flUp = pOther->GetAbsVelocity().z;
		if ( ( bDown ? flUp : -flUp ) > kClimbs || fabsf( vecThem.z - vecOn.z ) < kLadderGap )
			return true;
	}

	const Vector &vecTop = bDown ? vecOn : vecOff;
	int iTurn = m_LadderTurns.Count() - 1;
	while ( iTurn >= 0 && m_LadderTurns[iTurn].m_vecTop.DistToSqr( vecTop ) > 4.0f )
		iTurn--;
	if ( iTurn < 0 )
	{
		iTurn = m_LadderTurns.AddToTail();
		m_LadderTurns[iTurn].m_vecTop = vecTop;
		m_LadderTurns[iTurn].m_flTurn = 0.0f;
	}
	DynaTurn_t &turn = m_LadderTurns[iTurn];
	CBasePlayer *pTurn = ToBasePlayer( turn.m_hTurn.Get() );
	if ( pTurn && pTurn != pBot && pTurn->IsAlive() && pTurn->GetMoveType() != MOVETYPE_LADDER && fabsf( flNow - turn.m_flTurn ) < kLadderTurnLasts )
		return true;
	turn.m_hTurn = pBot;
	turn.m_flTurn = flNow;
	return false;
}

bool CDynamesh::LeavesLadder( CBasePlayer *pPlayer, Vector &vecEnd ) const
{
#ifdef HL2_DLL
	const float flUp = pPlayer->GetAbsVelocity().z;
	if ( pPlayer->GetMoveType() != MOVETYPE_LADDER || fabsf( flUp ) < kClimbs )
		return false;
	for ( int i = 0; i < CFuncLadder::GetLadderCount(); i++ )
	{
		CFuncLadder *pLadder = CFuncLadder::GetLadder( i );
		if ( !pLadder )
			continue;
		Vector vecTop, vecBottom;
		pLadder->GetTopPosition( vecTop );
		pLadder->GetBottomPosition( vecBottom );
		if ( CalcDistanceToLineSegment( pPlayer->GetAbsOrigin(), vecTop, vecBottom ) > kOnLadder )
			continue;
		vecEnd = ( flUp > 0.0f ) ? vecTop : vecBottom;
		return true;
	}
#endif
	return false;
}

bool CDynamesh::FindDismount( CBasePlayer *pPlayer, Vector &vecOff, bool &bTop )
{
#ifdef HL2_DLL
	const Vector vecFeet = pPlayer->GetAbsOrigin();
	for ( int i = 0; i < CFuncLadder::GetLadderCount(); i++ )
	{
		CFuncLadder *pLadder = CFuncLadder::GetLadder( i );
		if ( !pLadder )
			continue;
		Vector vecTop, vecBottom;
		pLadder->GetTopPosition( vecTop );
		pLadder->GetBottomPosition( vecBottom );
		bTop = vecFeet.DistToSqr( vecTop ) < vecFeet.DistToSqr( vecBottom );
		const Vector &vecEnd = bTop ? vecTop : vecBottom;
		if ( vecFeet.DistToSqr( vecEnd ) < Square( kAtLadderEnd ) && LadderDismount( vecEnd, vecFeet, vecOff ) )
			return true;
	}
#endif
	return false;
}

bool CDynamesh::IsLifted( int iSquare ) const
{
	const DynaWind_t *pWind = ( m_Squares[iSquare].m_nFlags & DYNA_SF_BLOWN ) ? WindAt( m_Squares[iSquare].Pos() ) : NULL;
	return pWind && pWind->m_bOn && pWind->m_bLifts;
}

// Would the wind carry it off between these two squares?
// flFar: distance until it's out. bCalm: the wind doesn't reach the first one.
bool CDynamesh::IsBlownAway( int iFrom, int iTo, float flFar, bool bLadder, bool bCalm ) const
{
	const DynaSquare_t &from = m_Squares[iFrom];
	const DynaSquare_t &to = m_Squares[iTo];
	const bool bBlown = ( from.m_nFlags & DYNA_SF_BLOWN ) && !bCalm;
	const DynaWind_t *pWind = ( to.m_nFlags & DYNA_SF_BLOWN ) ? WindAt( to.Pos() ) : NULL;
	if ( !pWind || ( bLadder && !pWind->m_bOnLadders && bBlown ) )
		return false;
	if ( !pWind->m_bOn )
		return pWind->m_flBackAt > 0.0f && flFar * kWindHaste > ( pWind->m_flBackAt - gpGlobals->curtime ) * m_Mover.m_flSpeed;
	if ( pWind->m_bLifts )
		return true;

	Vector2D vecStep( to.X() - from.X(), to.Y() - from.Y() );
	Vector2D vecPush( pWind->m_vecPush.x, pWind->m_vecPush.y );
	vecStep.NormalizeInPlace();
	vecPush.NormalizeInPlace();
	return vecStep.Dot( vecPush ) < -0.3f || ( !bBlown && pWind->m_flLong > kWindLong );
}

// most winds don't affect ladders
bool CDynamesh::IsShelter( const DynaStop_t &stop ) const
{
	const DynaWind_t *pWind = ( stop.m_nWay == DYNA_LADDER ) ? WindAt( stop.m_vecPos ) : NULL;
	return pWind && !pWind->m_bOnLadders;
}

// mark everything within a step of this box as dirty
void CDynamesh::MarkChanged( const Vector &vecMins, const Vector &vecMaxs )
{
	if ( !m_bActive || !m_UsedBlocks.Count() )
		return;

	const float flReach = DYNAMESH_SQUARE_SIZE * 1.5f + 2.0f;
	const int nX0 = clamp( ColumnOf( vecMins.x - flReach ), 0, DYNA_GRID_SIDE - 1 );
	const int nY0 = clamp( ColumnOf( vecMins.y - flReach ), 0, DYNA_GRID_SIDE - 1 );
	const int nX1 = clamp( ColumnOf( vecMaxs.x + flReach ), 0, DYNA_GRID_SIDE - 1 );
	const int nY1 = clamp( ColumnOf( vecMaxs.y + flReach ), 0, DYNA_GRID_SIDE - 1 );
	const float flLow = vecMins.z - m_Mover.m_flHeight - m_Mover.m_flStep;
	const float flHigh = vecMaxs.z + m_Mover.m_flHeight;

	for ( int nY = nY0; nY <= nY1; nY = ( nY / DYNA_BLOCK_SIDE + 1 ) * DYNA_BLOCK_SIDE )
	{
		for ( int nX = nX0; nX <= nX1; nX = ( nX / DYNA_BLOCK_SIDE + 1 ) * DYNA_BLOCK_SIDE )
		{
			DynaBlock_t *pBlock = BlockAt( nX, nY );
			if ( !pBlock || !pBlock->m_nSquares )
				continue;

			const int nLeft = nX % DYNA_BLOCK_SIDE;
			const int nRight = MIN( DYNA_BLOCK_SIDE - 1, nLeft + nX1 - nX );
			const unsigned short nBits = (unsigned short)( ( ( 1u << ( nRight + 1 ) ) - 1 ) & ~( ( 1u << nLeft ) - 1 ) );
			const int nTop = MIN( DYNA_BLOCK_SIDE - 1, nY % DYNA_BLOCK_SIDE + nY1 - nY );
			for ( int nRow = nY % DYNA_BLOCK_SIDE; nRow <= nTop; nRow++ )
				pBlock->m_nChanged[nRow] |= nBits;
			pBlock->m_nStamp++;

			if ( !pBlock->m_bChanged )
			{
				pBlock->m_bChanged = true;
				pBlock->m_flChangedLow = flLow;
				pBlock->m_flChangedHigh = flHigh;
				m_ChangedBlocks.AddToTail( ( pBlock->m_nY * DYNA_BLOCKS_SIDE ) + pBlock->m_nX );
			}
			else
			{
				pBlock->m_flChangedLow = MIN( pBlock->m_flChangedLow, flLow );
				pBlock->m_flChangedHigh = MAX( pBlock->m_flChangedHigh, flHigh );
			}
		}
	}

	// jumps go further
	const Vector vecBody( m_Mover.m_flHalfWidth, m_Mover.m_flHalfWidth, 0 );
	const Vector vecLow = vecMins - vecBody - Vector( 0, 0, m_Mover.m_flDuckHeight );
	const Vector vecHigh = vecMaxs + vecBody;
	const int nHops = m_Hops.Top();
	for ( int i = 0; i < nHops; i++ )
	{
		const DynaHop_t &hop = m_Hops[i];
		if ( !hop.m_bAlive || hop.m_nWay == DYNA_LADDER || hop.m_nWay == DYNA_WIND )
			continue;
		if ( MIN( hop.m_vecTakeOff.x, hop.m_vecLand.x ) > vecHigh.x || MAX( hop.m_vecTakeOff.x, hop.m_vecLand.x ) < vecLow.x )
			continue;
		if ( MIN( hop.m_vecTakeOff.y, hop.m_vecLand.y ) > vecHigh.y || MAX( hop.m_vecTakeOff.y, hop.m_vecLand.y ) < vecLow.y )
			continue;
		if ( MIN( MIN( hop.m_vecTakeOff.z, hop.m_vecLand.z ), hop.m_flOverZ ) > vecHigh.z || MAX( hop.m_vecTakeOff.z, hop.m_flOverZ ) < vecLow.z )
			continue;
		Queue( hop.m_iFrom, true );
	}
	m_bLaddersDue = true;
	const Vector vecAround( 64, 64, 64 );
	FOR_EACH_VEC( m_Winds, i )
	{
		if ( m_Winds[i].m_bLifts && IsBoxIntersectingBox( vecMins - vecAround, vecMaxs + vecAround, m_Winds[i].m_vecMins, m_Winds[i].m_vecMaxs ) )
			m_bWindsDue = true;
	}
}

// one dirty column
bool CDynamesh::RecheckNext( void )
{
	while ( m_ChangedBlocks.Count() )
	{
		DynaBlock_t *pBlock = m_pBlocks[m_ChangedBlocks.Tail()];
		for ( int nRow = 0; pBlock && nRow < DYNA_BLOCK_SIDE; nRow++ )
		{
			unsigned short &nBits = pBlock->m_nChanged[nRow];
			for ( int nBit = 0; nBits; nBit++ )
			{
				if ( !( nBits & ( 1 << nBit ) ) )
					continue;
				nBits &= ~( 1 << nBit );

				int iSquare = pBlock->m_iFirst[nRow * DYNA_BLOCK_SIDE + nBit];
				if ( iSquare < 0 )
					continue;
				while ( iSquare >= 0 )
				{
					const int iNext = m_Squares[iSquare].m_iNext;
					// a water square stands for everything down to the floor
					if ( m_Squares[iSquare].m_flZ >= pBlock->m_flChangedLow && ( m_Squares[iSquare].m_flZ <= pBlock->m_flChangedHigh || m_Squares[iSquare].Swims() ) )
						Recheck( iSquare );
					iSquare = iNext;
				}
				return true;
			}
		}

		if ( pBlock )
			pBlock->m_bChanged = false;
		m_ChangedBlocks.RemoveMultipleFromTail( 1 );
	}
	return false;
}

// floor may have moved a little
void CDynamesh::Recheck( int iSquare )
{
	DynaSquare_t &square = m_Squares[iSquare];
	if ( square.m_nLow & DYNA_LOW_PERCH )
		return;
	const Vector vecPos = square.Pos();
	const float flStep = m_Mover.m_flStep;

	trace_t tr;
	Sweep( vecPos + Vector( 0, 0, flStep ), vecPos - Vector( 0, 0, flStep ), m_Mover.m_flDuckHeight - flStep, tr );
	bool bGood = IsFloor( tr ) && IsReal( tr ) && Fits( tr.endpos + Vector( 0, 0, 0.1f ), m_Mover.m_flDuckHeight );
	if ( square.Swims() )
	{
		// a boat came or went
		tr.endpos = vecPos;
		tr.plane.normal.Init( 0, 0, 1 );
		float flZ = vecPos.z;
		FloatsAt( vecPos, flZ );
		bGood = SwimsAt( vecPos ) && Fits( vecPos, m_Mover.m_flHeight ) && fabsf( flZ - vecPos.z ) <= flStep;
	}
	if ( !bGood )
	{
		RemoveSquare( iSquare );
		return;
	}

	const bool bCrouch = !Fits( tr.endpos + Vector( 0, 0, 0.1f ), m_Mover.m_flHeight );
	const signed char nNormalX = (signed char)( tr.plane.normal.x * 100.0f );
	const signed char nNormalY = (signed char)( tr.plane.normal.y * 100.0f );
	const int nFlags = ( square.m_nFlags & ~( DYNA_SF_CROUCH | DYNA_SF_HURT | DYNA_SF_DEADLY | DYNA_SF_BLOWN ) ) | ( bCrouch ? DYNA_SF_CROUCH : 0 ) | HurtAt( tr.endpos ) | BlownAt( tr.endpos );
	if ( fabsf( tr.endpos.z - square.m_flZ ) > 0.25f || nNormalX != square.m_nNormalX || nNormalY != square.m_nNormalY || nFlags != square.m_nFlags )
	{
		square.m_flZ = tr.endpos.z;
		square.m_nNormalX = nNormalX;
		square.m_nNormalY = nNormalY;
		square.m_nFlags = nFlags;
		Touched( square );
	}
	Queue( iSquare, true );
}
