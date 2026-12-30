// Bots decide where to go with nav areas. If the map has none, make them from the Dynamesh.

#include "cbase.h"
#include "tf_bot.h"
#include "dynamesh/dynamesh.h"
#include "nav_mesh/tf_nav_mesh.h"
#include "tf_obj.h"
#include "doors.h"
#include "igamesystem.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

ConVar tf_bot_dynamesh_areas( "tf_bot_dynamesh_areas", "1", FCVAR_NONE, "On maps without a navmesh, let bots plan with areas made from the Dynamesh." );

static const float kFarthestSight = 5000.0f;
static const float kSmallArea = 100.0f;
static const double kSightTime = 0.0025;

struct AreaToLook_t
{
	CNavArea		*m_pArea;
	float			m_flFar;		// from the closest objective
};

class CTraceFilterSight : public CTraceFilter
{
public:
	virtual bool ShouldHitEntity( IHandleEntity *pHandleEntity, int contentsMask )
	{
		CBaseEntity *pEntity = EntityFromEntityHandle( pHandleEntity );
		return !pEntity || pEntity->IsWorld() || ( pEntity->IsBSPModel() && pEntity->IsSolid() && !pEntity->IsBaseObject() && !dynamic_cast< CBaseDoor * >( pEntity ) );
	}
};

class CTFDynameshAreas : public CAutoGameSystemPerFrame
{
public:
	CTFDynameshAreas() : CAutoGameSystemPerFrame( "CTFDynameshAreas" ) {}

	virtual void	LevelInitPreEntity( void )			{ Forget(); }
	virtual void	LevelShutdownPreEntity( void )		{ Forget(); }
	virtual void	FrameUpdatePostEntityThink( void );

private:
	void			Forget( void );
	void			Make( void );
	void			LookAround( void );
	void			SortLooks( void );
	void			LookBetween( CNavArea *pFrom, CNavArea *pTo );

	int				m_nMade;
	int				m_nSpots;
	int				m_iFrom, m_iTo;
	bool			m_bPVS;
	float			m_flNextTry;
	float			m_flMade;
	byte			m_PVS[ MAX_MAP_CLUSTERS / 8 ];
	CUtlVector< AreaToLook_t >	m_Looks;
};

static CTFDynameshAreas s_Areas;

void CTFDynameshAreas::Forget( void )
{
	m_nMade = m_nSpots = m_iFrom = m_iTo = 0;
	m_bPVS = false;
	m_Looks.Purge();
	m_flNextTry = m_flMade = 0.0f;
}

void CTFDynameshAreas::FrameUpdatePostEntityThink( void )
{
	if ( m_nMade )
	{
		if ( TheNavAreas.Count() != m_nMade )
			Forget();
		else if ( m_iFrom < m_nMade )
			LookAround();
		return;
	}

	if ( gpGlobals->curtime < m_flNextTry )
		return;
	m_flNextTry = gpGlobals->curtime + 0.25f;
	if ( tf_bot_dynamesh_areas.GetBool() && !TheNavAreas.Count() && !TheNavMesh->IsGenerating() && Dynamesh_IsActive() && Dynamesh_IsComplete() )
		Make();
}

static void Areas_ListObjectives( CUtlVector< Vector > &objectives )
{
	static const char *s_pszObjectives[] = { "team_control_point", "item_teamflag", "func_capturezone", "func_passtime_goal" };
	for ( int i = 0; i < ARRAYSIZE( s_pszObjectives ); i++ )
	{
		for ( CBaseEntity *pEntity = NULL; ( pEntity = gEntList.FindEntityByClassname( pEntity, s_pszObjectives[i] ) ) != NULL; )
			objectives.AddToTail( pEntity->WorldSpaceCenter() );
	}
}

void CTFDynameshAreas::Make( void )
{
	const double flStart = Plat_FloatTime();
	CUtlVector< Vector > starts;
	Areas_ListObjectives( starts );
	for ( int i = 0; i < ITFTeamSpawnAutoList::AutoList().Count(); i++ )
		starts.AddToTail( static_cast< CTFTeamSpawn * >( ITFTeamSpawnAutoList::AutoList()[i] )->GetAbsOrigin() );
	for ( int i = 1; i <= gpGlobals->maxClients; i++ )
	{
		CBasePlayer *pPlayer = UTIL_PlayerByIndex( i );
		if ( pPlayer && pPlayer->IsAlive() && !pPlayer->IsObserver() )
			starts.AddToTail( pPlayer->GetAbsOrigin() );
	}

	CUtlVector< DynaArea_t > shapes;
	CUtlVector< DynaAreaLink_t > links;
	Dynamesh_ListAreas( starts, shapes, links );
	if ( !shapes.Count() )
		return;

	CUtlVector< CNavArea * > areas;
	FOR_EACH_VEC( shapes, i )
	{
		const DynaArea_t &shape = shapes[i];
		CNavArea *pArea = TheNavMesh->CreateArea();
		pArea->Build( shape.m_vecCorner[0], shape.m_vecCorner[1], shape.m_vecCorner[3], shape.m_vecCorner[2] );
		pArea->SetAttributes( ( shape.m_bCrouch ? NAV_MESH_CROUCH : 0 ) | ( shape.m_bHurt ? NAV_MESH_AVOID : 0 ) );
		areas.AddToTail( pArea );
	}

	static const NavDirType s_Dirs[4] = { EAST, SOUTH, WEST, NORTH };
	FOR_EACH_VEC( links, i )
		areas[links[i].m_iFrom]->ConnectTo( areas[links[i].m_iTo], s_Dirs[links[i].m_iSide] );

	TheNavMesh->AddAreas( areas );
	TheTFNavMesh()->ScheduleRecomputationOfInternalData( CTFNavMesh::RESET );
	m_nMade = areas.Count();
	m_nSpots = m_iFrom = m_iTo = 0;
	m_bPVS = false;
	m_flMade = gpGlobals->curtime;
	SortLooks();
	DevMsg( "dynamesh: this map has no navmesh, made %d areas for the bots in %.0f ms\n", m_nMade, ( Plat_FloatTime() - flStart ) * 1000.0 );
}

static int Areas_CompareLooks( const AreaToLook_t *pLeft, const AreaToLook_t *pRight )
{
	return ( pLeft->m_flFar < pRight->m_flFar ) ? -1 : ( pLeft->m_flFar > pRight->m_flFar );
}

// Most fights are around the objectives.
void CTFDynameshAreas::SortLooks( void )
{
	CUtlVector< Vector > objectives;
	Areas_ListObjectives( objectives );

	m_Looks.SetCount( TheNavAreas.Count() );
	FOR_EACH_VEC( TheNavAreas, i )
	{
		m_Looks[i].m_pArea = TheNavAreas[i];
		m_Looks[i].m_flFar = FLT_MAX;
		FOR_EACH_VEC( objectives, j )
			m_Looks[i].m_flFar = MIN( m_Looks[i].m_flFar, ( TheNavAreas[i]->GetCenter() - objectives[j] ).LengthSqr() );
	}
	m_Looks.Sort( Areas_CompareLooks );
}

// Which areas see each other. Takes a while, so only a bit each tick.
void CTFDynameshAreas::LookAround( void )
{
	const double flUntil = Plat_FloatTime() + kSightTime;
	for ( ; m_nSpots < m_nMade; m_nSpots++ )
	{
		if ( Plat_FloatTime() > flUntil )
			return;
		TheNavAreas[m_nSpots]->ComputeHidingSpots();
	}

	const Vector vecEyes( 0, 0, 0.75f * HumanHeight );
	int nLooked = 0;
	for ( ; m_iFrom < m_nMade; m_iFrom++ )
	{
		CNavArea *pFrom = m_Looks[m_iFrom].m_pArea;
		if ( !m_bPVS )
		{
			m_bPVS = true;
			m_iTo = m_iFrom + 1;
			engine->GetPVSForCluster( engine->GetClusterForOrigin( pFrom->GetCenter() + vecEyes ), sizeof( m_PVS ), m_PVS );
		}
		for ( ; m_iTo < m_nMade; m_iTo++ )
		{
			if ( ( ++nLooked & 15 ) == 0 && Plat_FloatTime() > flUntil )
				return;

			CNavArea *pTo = m_Looks[m_iTo].m_pArea;
			if ( ( pFrom->GetCenter() - pTo->GetCenter() ).IsLengthGreaterThan( kFarthestSight ) )
				continue;

			Extent extent;
			pTo->GetExtent( &extent );
			if ( engine->CheckBoxInPVS( extent.lo + vecEyes, extent.hi + vecEyes, m_PVS, sizeof( m_PVS ) ) )
				LookBetween( pFrom, pTo );
		}
		m_bPVS = false;
	}

	TheTFNavMesh()->ScheduleRecomputationOfInternalData( CTFNavMesh::RESET );
	DevMsg( "dynamesh: worked out what the bots can see from where in %.1f s\n", gpGlobals->curtime - m_flMade );
}

static bool Areas_IsClear( const Vector &vecFrom, const Vector &vecTo )
{
	CTraceFilterSight filter;
	trace_t tr;
	UTIL_TraceLine( vecFrom, vecTo, MASK_BLOCKLOS, &filter, &tr );
	return tr.fraction >= 1.0f;
}

void CTFDynameshAreas::LookBetween( CNavArea *pFrom, CNavArea *pTo )
{
	const Vector vecEyes( 0, 0, 0.75f * HumanHeight );
	CNavArea *pAreas[2] = { pFrom, pTo };
	bool bAll[2], bAny = Areas_IsClear( pFrom->GetCenter() + vecEyes, pTo->GetCenter() + vecEyes );
	for ( int i = 0; i < 2; i++ )
	{
		// from the middle of one to the corners of the other
		CNavArea *pOther = pAreas[1 - i];
		bAll[i] = bAny;
		if ( bAny && pOther->GetSizeX() < kSmallArea && pOther->GetSizeY() < kSmallArea )
			continue;

		const NavCornerType nCorners[2] = { NORTH_WEST, SOUTH_EAST };
		bool bSeen[2];
		for ( int k = 0; k < 2; k++ )
			bSeen[k] = Areas_IsClear( pAreas[i]->GetCenter() + vecEyes, pOther->GetCorner( nCorners[k] ) * 0.9f + pOther->GetCenter() * 0.1f + vecEyes );
		bAll[i] = bAny && bSeen[0] && bSeen[1];
		bAny = bAny || bSeen[0] || bSeen[1];
	}

	if ( bAny )
	{
		pFrom->AddVisibleArea( pTo, bAll[0] );
		pTo->AddVisibleArea( pFrom, bAll[1] );
	}
}
