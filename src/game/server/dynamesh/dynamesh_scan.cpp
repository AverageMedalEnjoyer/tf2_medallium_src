// Explores the map outwards from the bots, square by square.

#include "cbase.h"
#include "dynamesh/dynamesh_internal.h"

#ifdef HL2_DLL
#include "func_ladder.h"
#endif
#include "SkyCamera.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

// ladders can restart the scan
static const int kLadderPasses = 6;

static const float kJumpOffLadder = 36.0f;

// updraft: how close to step in, how high up and how far out
static const float kWindBeside = 40.0f;
static const float kWindRise = 40.0f;
static const float kWindOut = 40.0f;
static const float kWindRoom = 12.0f;
static const float kWindFeel = 4.0f;
static const float kWindClear = 8.0f;
static const float kWindDelay = 2.0f;

// huge empty areas, do the rest of the map first after this many
static const int kMostFromBots = 100000;
static const int kMostFromSeed = 20000;
static const int kFewLeft = 64;

void CDynamesh::StartScan( void )
{
	m_flScanCost = 0.0;
	m_flScanTime = 0.0f;
	m_bUrgent = false;

	// bots first
	for ( int nPass = 0; nPass < 2; nPass++ )
	{
		for ( int i = 1; i <= gpGlobals->maxClients; i++ )
		{
			CBasePlayer *pPlayer = UTIL_PlayerByIndex( i );
			if ( pPlayer && pPlayer->IsAlive() && !pPlayer->IsObserver() && m_pHost->IsBot( pPlayer ) == ( nPass == 0 ) )
				Seed( pPlayer->GetAbsOrigin() );
		}
	}

	FindSeeds();
	m_nSeedLimit = kMostFromBots;
}

// Entities and both sides of anything door sized, once everything walkable is done.
void CDynamesh::FindSeeds( void )
{
	// not the 3D skybox
	CSkyCamera *pSky = GetCurrentSkyCamera();
	const int nSkyArea = pSky ? engine->GetArea( pSky->GetAbsOrigin() ) : -1;

	m_Seeds.RemoveAll();
	for ( CBaseEntity *pEntity = gEntList.FirstEnt(); pEntity; pEntity = gEntList.NextEnt( pEntity ) )
	{
		if ( pEntity->IsWorld() || pEntity->IsPlayer() || pEntity->IsBaseCombatWeapon() )
			continue;

		Vector vecAt = pEntity->GetAbsOrigin();
		if ( pEntity->GetSolid() != SOLID_NONE )
		{
			Vector vecMins, vecMaxs;
			pEntity->CollisionProp()->WorldSpaceAABB( &vecMins, &vecMaxs );
			const Vector vecSize = vecMaxs - vecMins;
			vecAt = ( vecMins + vecMaxs ) * 0.5f;
			if ( vecSize.z > 64.0f && MIN( vecSize.x, vecSize.y ) < 64.0f )
			{
				const Vector vecOut = ( vecSize.x < vecSize.y ) ? Vector( vecSize.x * 0.5f + 32.0f, 0, 0 ) : Vector( 0, vecSize.y * 0.5f + 32.0f, 0 );
				m_Seeds.AddToTail( vecAt + vecOut );
				m_Seeds.AddToTail( vecAt - vecOut );
				continue;
			}
			vecAt.z = vecMaxs.z + 1.0f;
		}
		if ( vecAt != vec3_origin )
			m_Seeds.AddToTail( vecAt );
	}
	m_pHost->AddStartingPoints( m_Seeds );

	for ( int i = m_Seeds.Count() - 1; i >= 0; i-- )
	{
		if ( nSkyArea >= 0 && engine->GetArea( m_Seeds[i] ) == nSkyArea )
			m_Seeds.FastRemove( i );
	}
}

bool CDynamesh::SeedNext( void )
{
	if ( !m_Seeds.Count() )
		return false;

	const Vector vecAt = m_Seeds.Tail();
	m_Seeds.RemoveMultipleFromTail( 1 );
	if ( !enginetrace->PointOutsideWorld( vecAt ) )
	{
		m_nSeedLimit = m_Squares.Count() + kMostFromSeed;
		Seed( vecAt );
	}
	return true;
}

bool CDynamesh::Seed( const Vector &vecPoint )
{
	if ( !m_bActive )
		return false;

	const float flHeights[2] = { m_Mover.m_flHeight, m_Mover.m_flDuckHeight };
	Vector vecAt = vecPoint;
	DynaFloor_t floor;
	floor.m_vecNormal.Init( 0, 0, 1 );
	floor.m_bGood = true;
	const bool bSwims = FloatsAt( vecPoint, vecAt.z );
	for ( int i = 0; i < 2; i++ )
	{
		if ( !bSwims )
		{
			// might be in the floor or in the air
			trace_t tr;
			Sweep( vecPoint + Vector( 0, 0, 8 ), vecPoint - Vector( 0, 0, 200 ), flHeights[i], tr );
			if ( tr.startsolid )
				Sweep( vecPoint + Vector( 0, 0, 1 ), vecPoint - Vector( 0, 0, 200 ), flHeights[i], tr );
			if ( !IsFloor( tr ) || !IsReal( tr ) )
				continue;
			vecAt = tr.endpos;
			if ( !FloatsAt( tr.endpos, vecAt.z ) )
				floor.m_vecNormal = tr.plane.normal;
		}

		if ( FindInColumn( ColumnOf( vecAt.x ), ColumnOf( vecAt.y ), vecAt.z, 24.0f ) >= 0 )
			return true;

		const int iSquare = NewSquare( vecAt, floor, i == 1 );
		if ( iSquare < 0 )
			return false;
		Queue( iSquare, false );

		if ( !m_bScanning )
		{
			m_bScanning = true;
			m_flScanStarted = Plat_FloatTime();
			m_nLadderPasses = 0;
		}
		m_bLaddersDue = m_bWindsDue = true;
		return true;
	}
	return false;
}

// changes before new stuff
void CDynamesh::Queue( int iSquare, bool bFirst )
{
	DynaSquare_t &square = m_Squares[iSquare];
	if ( ( square.m_nFlags & DYNA_SF_QUEUED ) || ( square.m_nLow & DYNA_LOW_PERCH ) )
		return;

	square.m_nFlags |= DYNA_SF_QUEUED;
	( bFirst ? m_Again : m_Queue ).AddToTail( iSquare );
}

// one step of work, false when there's nothing left
bool CDynamesh::ScanNext( void )
{
	// things that keep moving mustn't hold up the rest of the map
	m_bNewFirst = m_bScanning && !m_bNewFirst;
	for ( int nTry = 0; nTry < 2; nTry++ )
	{
		const int nList = m_bNewFirst ? 1 - nTry : nTry;
		if ( m_bNewFirst && nList == 0 && m_Again.Count() - m_iAgain < kFewLeft )
			break;
		CUtlVector< int > &list = nList ? m_Queue : m_Again;
		int &iNext = nList ? m_iQueue : m_iAgain;
		if ( nList == 1 && m_nSeedLimit > 0 && m_Squares.Count() >= m_nSeedLimit && iNext < list.Count() )
		{
			DevMsg( "dynamesh: %d squares, %d of them left for later\n", m_Squares.Count(), list.Count() - iNext );
			for ( int i = iNext; i < list.Count(); i++ )
				m_Later.AddToTail( list[i] );
			iNext = list.Count();
		}
		while ( iNext < list.Count() )
		{
			const int iSquare = list[iNext++];
			const DynaSquare_t &square = m_Squares[iSquare];
			if ( !square.IsAlive() || !( square.m_nFlags & DYNA_SF_QUEUED ) )
				continue;

			// compact the queue
			if ( iNext > 4096 )
			{
				list.RemoveMultipleFromHead( iNext );
				iNext = 0;
			}

			m_bUrgent = ( nList == 0 );
			Explore( iSquare );
			return true;
		}
		list.RemoveAll();
		iNext = 0;
	}

	// walking is done, now ladders and the rest
	if ( m_bLaddersDue )
	{
		m_bLaddersDue = false;
		LinkLadders();
		return true;
	}
	if ( m_bWindsDue && gpGlobals->curtime >= m_flNextWindLink )
	{
		m_bWindsDue = false;
		m_flNextWindLink = gpGlobals->curtime + kWindDelay;
		LinkWinds();
		return true;
	}
	if ( SeedNext() )
		return true;
	if ( m_Later.Count() )
	{
		if ( m_bScanning )
		{
			m_bScanning = false;
			m_flScanTime += Plat_FloatTime() - m_flScanStarted;
			DevMsg( "dynamesh: %d squares after %.1f s, and more to come\n", m_Squares.Count(), m_flScanTime );
		}
		m_nSeedLimit = 0;
		m_Queue.Swap( m_Later );
		m_iQueue = 0;
		return true;
	}

	if ( m_bScanning )
	{
		m_bScanning = false;
		m_flScanTime += Plat_FloatTime() - m_flScanStarted;
		DevMsg( "dynamesh: %d squares after %.1f s\n", m_Squares.Count(), m_flScanTime );
	}
	return false;
}

void CDynamesh::Explore( int iSquare )
{
	DynaSquare_t &square = m_Squares[iSquare];
	square.m_nFlags &= ~DYNA_SF_QUEUED;

	// jumps get redone, ladders and winds don't
	for ( int iHop = square.m_iHopsOut; iHop >= 0; )
	{
		const int iNext = m_Hops[iHop].m_iNext;
		if ( m_Hops[iHop].m_nWay != DYNA_LADDER && m_Hops[iHop].m_nWay != DYNA_WIND && !m_Hops[iHop].m_nOwner )
			RemoveHop( iHop );
		iHop = iNext;
	}

	m_nEdges = 0;
	for ( int iSide = 0; iSide < DYNA_SIDES; iSide++ )
		ExploreSide( iSquare, iSide );
	for ( int iSide = 0; iSide < DYNA_SIDES && m_Squares[iSquare].Swims(); iSide++ )
		TryDive( iSquare, iSide );
	for ( int iSide = 0; iSide < DYNA_SIDES && !( m_Squares[iSquare].m_nFlags & DYNA_SF_CROUCH ); iSide++ )
	{
		const int iTurn = ( iSide + 1 ) & 3;
		if ( m_nEdges & ( ( 1 << iSide ) | ( 1 << iTurn ) ) )
			TryLeapAcross( iSquare, iSide );
		else if ( m_Squares[iSquare].m_iSide[iSide] < 0 && m_Squares[iSquare].m_iSide[iTurn] < 0 )
			TryCorner( iSquare, iSide );
	}
	if ( !( m_Squares[iSquare].m_nFlags & DYNA_SF_CROUCH ) && !m_Squares[iSquare].Swims() )
	{
		TryHoleAtCorner( iSquare, 0 );
		TryHoleAtCorner( iSquare, 2 );
	}

	square.m_nFlags |= DYNA_SF_EXPLORED;
	LookAtGround( iSquare );
	m_nExplored++;
}

int CDynamesh::LadderEnd( CBaseEntity *pEntity, const Vector &vecEnd, bool bSeed )
{
#ifdef HL2_DLL
	CFuncLadder *pLadder = static_cast< CFuncLadder * >( pEntity );
	Vector vecTop, vecBottom;
	pLadder->GetTopPosition( vecTop );
	pLadder->GetBottomPosition( vecBottom );
	const Vector &vecOther = ( vecEnd == vecTop ) ? vecBottom : vecTop;

	int iBest = -1;
	float flBest = FLT_MAX;
	for ( int i = 0; i < pLadder->GetDismountCount(); i++ )
	{
		CInfoLadderDismount *pDismount = pLadder->GetDismount( i );
		if ( !pDismount )
			continue;

		const Vector vecAt = pDismount->GetAbsOrigin();
		const float flApart = vecAt.DistToSqr( vecEnd );
		if ( flApart > vecAt.DistToSqr( vecOther ) || flApart >= flBest )
			continue;

		if ( bSeed )
			Seed( vecAt );
		const int iSquare = NearestSquare( vecAt, 32.0f, 24.0f, 48.0f );
		if ( iSquare >= 0 )
		{
			iBest = iSquare;
			flBest = flApart;
		}
	}
	if ( iBest >= 0 )
		return iBest;

	// no floor at the end, so wherever a jump gets it
	const bool bTop = ( vecEnd.z > vecOther.z );
	const float flUp = bTop ? kJumpOffLadder : 24.0f;
	if ( bSeed )
	{
		Seed( vecEnd );
		const Vector vecOver = vecEnd + Vector( 0, 0, flUp + 2.0f );
		for ( int i = 0; bTop && i < 8; i++ )
		{
			const float flAngle = i * M_PI_F / 4.0f;
			const Vector vecBeside = vecOver + Vector( cosf( flAngle ), sinf( flAngle ), 0 ) * 48.0f;
			if ( IsLadderClear( vecOver, vecBeside ) )
				Seed( vecBeside );
		}
	}
	return NearestSquare( vecEnd, 56.0f, flUp, 64.0f );
#else
	return -1;
#endif
}

bool CDynamesh::LadderDismount( const Vector &vecEnd, const Vector &vecTowards, Vector &vecDismount )
{
	bool bFound = false;
#ifdef HL2_DLL
	float flBest = FLT_MAX;
	for ( int i = 0; i < CFuncLadder::GetLadderCount(); i++ )
	{
		CFuncLadder *pLadder = CFuncLadder::GetLadder( i );
		if ( !pLadder )
			continue;

		Vector vecTop, vecBottom;
		pLadder->GetTopPosition( vecTop );
		pLadder->GetBottomPosition( vecBottom );
		if ( vecEnd.DistToSqr( vecTop ) > 4.0f && vecEnd.DistToSqr( vecBottom ) > 4.0f )
			continue;

		for ( int j = 0; j < pLadder->GetDismountCount(); j++ )
		{
			// gamemovement doesn't look further either
			CInfoLadderDismount *pDismount = pLadder->GetDismount( j );
			if ( !pDismount || pDismount->GetAbsOrigin().DistToSqr( vecEnd ) > Square( 100.0f ) || fabsf( pDismount->GetAbsOrigin().z - vecEnd.z ) > 48.0f )
				continue;
			const float flApart = pDismount->GetAbsOrigin().DistToSqr( vecTowards );
			if ( flApart < flBest )
			{
				flBest = flApart;
				vecDismount = pDismount->GetAbsOrigin();
				bFound = true;
			}
		}
	}
#endif
	return bFound;
}

bool CDynamesh::IsLadderClear( const Vector &vecBottom, const Vector &vecTop )
{
	Ray_t ray;
	ray.Init( vecBottom + Vector( 0, 0, 1 ), vecTop + Vector( 0, 0, 1 ) );
	trace_t tr;
	enginetrace->TraceRay( ray, MASK_PLAYERSOLID, &m_Filter, &tr );
	m_nTraces++;
	return tr.fraction >= 1.0f || IsLoose( tr.m_pEnt );
}

void CDynamesh::UnlinkLadder( int iFrom, int iTo, DynaWay_t nWay )
{
	for ( int iHop = m_Squares[iFrom].m_iHopsOut; iHop >= 0; iHop = m_Hops[iHop].m_iNext )
	{
		if ( m_Hops[iHop].m_nWay == nWay && m_Hops[iHop].m_iTo == iTo )
		{
			RemoveHop( iHop );
			return;
		}
	}
}

// Can you get out of the updraft here? Has to be under a ceiling if something above is deadly.
bool CDynamesh::FindUpdraft( const DynaWind_t &wind, int iSquare, Vector &vecUnder, float &flLow )
{
	const float flHalf = m_Mover.m_flHalfWidth;
	const Vector vecLand = m_Squares[iSquare].Pos() + Vector( 0, 0, 2.0f );
	Vector vecEdge = vecLand;
	for ( int nAxis = 0; nAxis < 2; nAxis++ )
	{
		const float flMin = wind.m_vecMins[nAxis] + flHalf, flMax = wind.m_vecMaxs[nAxis] - flHalf;
		vecEdge[nAxis] = ( flMin < flMax ) ? clamp( vecLand[nAxis], flMin, flMax ) : ( flMin + flMax ) * 0.5f;
	}

	// not around the corner
	Vector vecIn = vecEdge - vecLand;
	if ( ( fabsf( vecIn.x ) > 8.0f && fabsf( vecIn.y ) > 8.0f ) || VectorNormalize( vecIn ) < 1.0f )
		return false;
	const Vector vecSide = Vector( -vecIn.y, vecIn.x, 0 ) * kWindRoom;

	const float flTop = MAX( wind.m_vecMaxs.z, vecLand.z );
	const Vector vecBody( flHalf, flHalf, 0 );
	float flFirst = -1.0f, flLast = -1.0f;
	trace_t tr;
	for ( float flMore = 0.0f; flMore <= kWindOut; flMore += kWindFeel )
	{
		const Vector vecTry = vecEdge + vecIn * flMore;
		Sweep( vecTry, vecTry - Vector( 0, 0, kWindRise ), m_Mover.m_flHeight, tr );
		bool bClear = ( !tr.startsolid && tr.fraction >= 1.0f );
		for ( int nSide = -1; bClear && nSide <= 1; nSide++ )
		{
			const Vector vecHere = vecTry + vecSide * (float)nSide;
			Sweep( vecHere, vecLand + vecSide * (float)nSide, m_Mover.m_flDuckHeight, tr );
			bClear = ( !tr.startsolid && tr.fraction >= 1.0f );
			if ( bClear )
			{
				Sweep( vecHere, Vector( vecHere.x, vecHere.y, flTop ), m_Mover.m_flHeight, tr );
				bClear = !tr.startsolid && !( HurtIn( vecHere - vecBody, tr.endpos + vecBody + Vector( 0, 0, m_Mover.m_flHeight ) ) & DYNA_SF_DEADLY );
			}
		}
		if ( bClear )
		{
			flFirst = ( flFirst < 0.0f ) ? flMore : flFirst;
			flLast = flMore;
		}
		else if ( flFirst >= 0.0f )
		{
			break;
		}
	}
	if ( flFirst < 0.0f )
		return false;
	vecUnder = vecEdge + vecIn * MIN( flFirst + 8.0f, ( flFirst + flLast ) * 0.5f );

	Sweep( vecUnder, Vector( vecUnder.x, vecUnder.y, MIN( wind.m_vecMins.z, vecUnder.z ) ), m_Mover.m_flHeight, tr );
	flLow = tr.startsolid ? vecUnder.z : tr.endpos.z;
	return true;
}

// Hovering under a ceiling is safe, find out where.
void CDynamesh::LookForRoof( DynaWind_t &wind, float flZ )
{
	const float flHalf = m_Mover.m_flHalfWidth;
	const float flX = wind.m_vecMaxs.x - wind.m_vecMins.x - flHalf * 2.0f, flY = wind.m_vecMaxs.y - wind.m_vecMins.y - flHalf * 2.0f;
	wind.m_nCellsX = wind.m_nCellsY = 0;
	if ( flX < 0.0f || flY < 0.0f )
		return;
	wind.m_flCell = MAX( 8.0f, MAX( flX, flY ) / ( DYNA_WIND_CELLS - 1 ) );
	wind.m_nCellsX = MIN( DYNA_WIND_CELLS, (int)( flX / wind.m_flCell ) + 1 );
	wind.m_nCellsY = MIN( DYNA_WIND_CELLS, (int)( flY / wind.m_flCell ) + 1 );

	const float flTop = MAX( wind.m_vecMaxs.z, flZ );
	const Vector vecBody( flHalf, flHalf, 0 );
	bool bSafe[DYNA_WIND_CELLS][DYNA_WIND_CELLS];
	trace_t tr;
	for ( int nY = 0; nY < wind.m_nCellsY; nY++ )
	{
		for ( int nX = 0; nX < wind.m_nCellsX; nX++ )
		{
			const Vector vecHere( wind.m_vecMins.x + flHalf + nX * wind.m_flCell, wind.m_vecMins.y + flHalf + nY * wind.m_flCell, flZ );
			Sweep( vecHere, Vector( vecHere.x, vecHere.y, flTop ), m_Mover.m_flHeight, tr );
			bSafe[nY][nX] = !tr.startsolid && !( HurtIn( vecHere - vecBody, tr.endpos + vecBody + Vector( 0, 0, m_Mover.m_flHeight ) ) & DYNA_SF_DEADLY );
		}
	}

	// not right at the edge
	for ( int nY = 0; nY < wind.m_nCellsY; nY++ )
	{
		for ( int nX = 0; nX < wind.m_nCellsX; nX++ )
		{
			wind.m_bRoof[nY][nX] = bSafe[nY][nX] && ( nX == 0 || bSafe[nY][nX - 1] ) && ( nX + 1 == wind.m_nCellsX || bSafe[nY][nX + 1] ) &&
				( nY == 0 || bSafe[nY - 1][nX] ) && ( nY + 1 == wind.m_nCellsY || bSafe[nY + 1][nX] );
		}
	}
}

bool CDynamesh::CellAt( const DynaWind_t &wind, const Vector &vecPos, int &nX, int &nY ) const
{
	float flBest = Square( MAX( 32.0f, wind.m_flCell * 2.0f ) );
	bool bFound = false;
	for ( int y = 0; y < wind.m_nCellsY; y++ )
	{
		for ( int x = 0; x < wind.m_nCellsX; x++ )
		{
			if ( !wind.m_bRoof[y][x] )
				continue;
			const float flApart = Square( wind.m_vecMins.x + m_Mover.m_flHalfWidth + x * wind.m_flCell - vecPos.x ) + Square( wind.m_vecMins.y + m_Mover.m_flHalfWidth + y * wind.m_flCell - vecPos.y );
			if ( flApart < flBest )
			{
				flBest = flApart;
				nX = x;
				nY = y;
				bFound = true;
			}
		}
	}
	return bFound;
}

// flood fill in cells, -1 = no way
void CDynamesh::FloodRoof( const DynaWind_t &wind, const Vector &vecFrom, short nFar[DYNA_WIND_CELLS][DYNA_WIND_CELLS] ) const
{
	for ( int y = 0; y < DYNA_WIND_CELLS; y++ )
	{
		for ( int x = 0; x < DYNA_WIND_CELLS; x++ )
			nFar[y][x] = -1;
	}

	int nX, nY;
	if ( !CellAt( wind, vecFrom, nX, nY ) )
		return;
	short nQueue[DYNA_WIND_CELLS * DYNA_WIND_CELLS];
	int nFirst = 0, nLast = 0;
	nQueue[nLast++] = nY * DYNA_WIND_CELLS + nX;
	nFar[nY][nX] = 0;
	while ( nFirst < nLast )
	{
		const int nCell = nQueue[nFirst++];
		for ( int iSide = 0; iSide < 4; iSide++ )
		{
			const int x = nCell % DYNA_WIND_CELLS + g_DynaSideX[iSide], y = nCell / DYNA_WIND_CELLS + g_DynaSideY[iSide];
			if ( x < 0 || y < 0 || x >= wind.m_nCellsX || y >= wind.m_nCellsY || !wind.m_bRoof[y][x] || nFar[y][x] >= 0 )
				continue;
			nFar[y][x] = nFar[nCell / DYNA_WIND_CELLS][nCell % DYNA_WIND_CELLS] + 1;
			nQueue[nLast++] = y * DYNA_WIND_CELLS + x;
		}
	}
}

bool CDynamesh::FloatTo( const Vector &vecFeet, const Vector &vecUnder, Vector &vecNext ) const
{
	const DynaWind_t *pWind = WindAt( vecFeet );
	if ( !pWind || !pWind->m_bLifts )
		return false;
	short nFar[DYNA_WIND_CELLS][DYNA_WIND_CELLS];
	FloodRoof( *pWind, vecUnder, nFar );

	// only paths with a roof the whole way
	int nX = 0, nY = 0;
	float flBest = FLT_MAX;
	for ( int y = 0; y < pWind->m_nCellsY; y++ )
	{
		for ( int x = 0; x < pWind->m_nCellsX; x++ )
		{
			if ( nFar[y][x] < 0 )
				continue;
			const float flApart = Square( pWind->m_vecMins.x + m_Mover.m_flHalfWidth + x * pWind->m_flCell - vecFeet.x ) + Square( pWind->m_vecMins.y + m_Mover.m_flHalfWidth + y * pWind->m_flCell - vecFeet.y );
			if ( flApart < flBest )
			{
				flBest = flApart;
				nX = x;
				nY = y;
			}
		}
	}
	if ( flBest == FLT_MAX )
		return false;

	// get back under it first
	vecNext = Vector( pWind->m_vecMins.x + m_Mover.m_flHalfWidth + nX * pWind->m_flCell, pWind->m_vecMins.y + m_Mover.m_flHalfWidth + nY * pWind->m_flCell, vecFeet.z );
	if ( ( vecNext - vecFeet ).Length2D() > pWind->m_flCell * 1.5f )
		return true;
	for ( int n = 0; n < 3 && nFar[nY][nX] > 0; n++ )
	{
		int iBest = -1;
		for ( int iSide = 0; iSide < 4 && iBest < 0; iSide++ )
		{
			const int x = nX + g_DynaSideX[iSide], y = nY + g_DynaSideY[iSide];
			if ( x >= 0 && y >= 0 && x < pWind->m_nCellsX && y < pWind->m_nCellsY && nFar[y][x] >= 0 && nFar[y][x] < nFar[nY][nX] )
				iBest = iSide;
		}
		if ( iBest < 0 )
			break;
		nX += g_DynaSideX[iBest];
		nY += g_DynaSideY[iBest];
	}
	vecNext.x = pWind->m_vecMins.x + m_Mover.m_flHalfWidth + nX * pWind->m_flCell;
	vecNext.y = pWind->m_vecMins.y + m_Mover.m_flHalfWidth + nY * pWind->m_flCell;
	return true;
}

// iTo -1 = closest exit
bool CDynamesh::FindOpening( const Vector &vecFeet, int iSquare, DynaStop_t &stop )
{
	const DynaWind_t *pWind = WindAt( vecFeet );
	if ( !pWind || !pWind->m_bOn || !pWind->m_bLifts )
		return false;

	int iBest = -1;
	float flBest = FLT_MAX;
	for ( int i = 0; i < m_Hops.Top(); i++ )
	{
		const DynaHop_t &hop = m_Hops[i];
		if ( !hop.m_bAlive || hop.m_nWay != DYNA_WIND || ( iSquare >= 0 && hop.m_iTo != iSquare ) ||
			 hop.m_vecLand.x < pWind->m_vecMins.x || hop.m_vecLand.x > pWind->m_vecMaxs.x || hop.m_vecLand.y < pWind->m_vecMins.y || hop.m_vecLand.y > pWind->m_vecMaxs.y )
			continue;
		const float flApart = ( hop.m_vecLand - vecFeet ).Length2DSqr();
		if ( flApart < flBest )
		{
			flBest = flApart;
			iBest = i;
		}
	}
	if ( iBest < 0 )
		return false;

	const DynaHop_t &hop = m_Hops[iBest];
	const DynaSquare_t &square = m_Squares[hop.m_iTo];
	stop.m_vecPos = square.Pos();
	stop.m_vecTakeOff = stop.m_vecLand = hop.m_vecLand;
	stop.m_flOverZ = square.m_flZ;
	stop.m_iSquare = hop.m_iTo;
	stop.m_iHop = -1;
	stop.m_nSerial = square.m_nSerial;
	stop.m_nWay = DYNA_WIND;
	stop.m_bHole = stop.m_bCrouch = stop.m_bBrink = stop.m_bSwims = false;
	return true;
}

// Updraft: goes up until there's an exit at the side.
struct DynaUpdraft_t
{
	int				m_iSquare;
	int				m_nSide;
	Vector			m_vecUnder;
};

static bool Dyna_IsNearWind( const DynaWind_t &wind, const Vector &vecPos, float flApart )
{
	return vecPos.x > wind.m_vecMins.x - flApart && vecPos.x < wind.m_vecMaxs.x + flApart && vecPos.y > wind.m_vecMins.y - flApart && vecPos.y < wind.m_vecMaxs.y + flApart;
}

void CDynamesh::LinkWinds( void )
{
	FOR_EACH_VEC( m_Winds, iWind )
	{
		DynaWind_t &wind = m_Winds[iWind];
		if ( !wind.m_bOn || !wind.m_bLifts )
			continue;
		const float flClear = m_Mover.m_flHalfWidth + kWindClear;
		CUtlVector< DynaUpdraft_t > updrafts;

		CUtlVector< int > beside;
		const int nX1 = ColumnOf( wind.m_vecMaxs.x + kWindBeside ), nY1 = ColumnOf( wind.m_vecMaxs.y + kWindBeside );
		for ( int nY = ColumnOf( wind.m_vecMins.y - kWindBeside ); nY <= nY1; nY++ )
		{
			for ( int nX = ColumnOf( wind.m_vecMins.x - kWindBeside ); nX <= nX1; nX++ )
			{
				for ( int i = FirstInColumn( nX, nY ); i >= 0; i = m_Squares[i].m_iNext )
				{
					const DynaSquare_t &square = m_Squares[i];
					if ( !( square.m_nFlags & ( DYNA_SF_BLOWN | DYNA_SF_DEADLY | DYNA_SF_CROUCH ) ) &&
						 square.m_flZ > wind.m_vecMins.z - m_Mover.m_flHeight && square.m_flZ < wind.m_vecMaxs.z )
						beside.AddToTail( i );
				}
			}
		}

		const float flPull = wind.m_vecPush.z - m_Mover.m_flGravity;
		FOR_EACH_VEC( beside, i )
		{
			Vector vecUnder;
			float flLow;
			if ( !FindUpdraft( wind, beside[i], vecUnder, flLow ) )
				continue;

			const Vector vecLand = m_Squares[beside[i]].Pos();
			DynaUpdraft_t &updraft = updrafts[updrafts.AddToTail()];
			updraft.m_iSquare = beside[i];
			updraft.m_vecUnder = vecUnder;
			updraft.m_nSide = ( fabsf( vecUnder.x - vecLand.x ) > fabsf( vecUnder.y - vecLand.y ) ) ? ( vecUnder.x > vecLand.x ? 0 : 1 ) : ( vecUnder.y > vecLand.y ? 2 : 3 );
			FOR_EACH_VEC( beside, j )
			{
				const Vector vecFrom = m_Squares[beside[j]].Pos();
				const float flRise = vecLand.z - vecFrom.z;
				if ( flRise < kWindRise || vecFrom.z + m_Mover.m_flStep < flLow )
					continue;
				if ( Dyna_IsNearWind( wind, vecFrom, flClear ) )
					continue;

				// lifts off right away, so the entry point matters
				const Vector vecIn( vecUnder.x, vecUnder.y, vecFrom.z );
				if ( ( vecIn - vecFrom ).Length2D() > m_Mover.m_flSpeed * 0.8f * sqrtf( 2.0f * flRise / flPull ) )
					continue;
				if ( IsBlocked( vecFrom, vecIn, 1.0f ) )
					UnlinkLadder( beside[j], beside[i], DYNA_WIND );
				else
					NewHop( beside[j], beside[i], DYNA_WIND, vecIn, vecUnder, vecLand.z );
			}
		}

		// can't fall back out, so it has to go sideways under the roof
		float flHighest = -FLT_MAX;
		FOR_EACH_VEC( updrafts, i )
			flHighest = MAX( flHighest, updrafts[i].m_vecUnder.z );
		if ( updrafts.Count() )
			LookForRoof( wind, flHighest );
		FOR_EACH_VEC( updrafts, i )
		{
			const DynaUpdraft_t &from = updrafts[i];
			const Vector vecFrom = m_Squares[from.m_iSquare].Pos();
			const Vector vecIn( from.m_vecUnder.x, from.m_vecUnder.y, vecFrom.z );
			if ( from.m_vecUnder.z < flHighest - kWindRise || Dyna_IsNearWind( wind, vecFrom, flClear ) || IsBlocked( vecFrom, vecIn, 1.0f ) )
				continue;

			short nFar[DYNA_WIND_CELLS][DYNA_WIND_CELLS];
			FloodRoof( wind, from.m_vecUnder, nFar );
			for ( int nSide = 0; nSide < 4; nSide++ )
			{
				int iBest = -1;
				float flBest = FLT_MAX;
				for ( int j = 0; j < updrafts.Count() && nSide != from.m_nSide; j++ )
				{
					const DynaUpdraft_t &to = updrafts[j];
					int nX, nY;
					if ( to.m_nSide != nSide || to.m_vecUnder.z < flHighest - kWindRise || !CellAt( wind, to.m_vecUnder, nX, nY ) || nFar[nY][nX] < 0 )
						continue;
					const float flFar = nFar[nY][nX] * wind.m_flCell + ( m_Squares[to.m_iSquare].Pos() - to.m_vecUnder ).Length2D();
					if ( flFar < flBest )
					{
						flBest = flFar;
						iBest = j;
					}
				}
				if ( iBest >= 0 )
					NewHop( from.m_iSquare, updrafts[iBest].m_iSquare, DYNA_WIND, vecIn, updrafts[iBest].m_vecUnder, m_Squares[updrafts[iBest].m_iSquare].m_flZ );
			}
		}
	}
}

void CDynamesh::UnlinkWind( const DynaWind_t &wind )
{
	for ( int i = 0; i < m_Hops.Top(); i++ )
	{
		const DynaHop_t &hop = m_Hops[i];
		if ( hop.m_bAlive && hop.m_nWay == DYNA_WIND && hop.m_vecTakeOff.x > wind.m_vecMins.x && hop.m_vecTakeOff.x < wind.m_vecMaxs.x &&
			 hop.m_vecTakeOff.y > wind.m_vecMins.y && hop.m_vecTakeOff.y < wind.m_vecMaxs.y )
			RemoveHop( i );
	}
}

// bottom isn't reachable, get on from the side as low as possible
void CDynamesh::LinkLadderAside( const Vector &vecBottom, const Vector &vecTop, int iHigh )
{
	static const float kStepUp = 16.0f;
	static const float kLeastClimb = 72.0f;
	static const float kReach = 32.0f;

	Ray_t ray;
	ray.Init( vecTop + Vector( 0, 0, 1 ), vecBottom + Vector( 0, 0, 1 ) );
	trace_t tr;
	enginetrace->TraceRay( ray, MASK_PLAYERSOLID, &m_Filter, &tr );
	m_nTraces++;

	Vector vecAlong = vecTop - vecBottom;
	const float flLength = VectorNormalize( vecAlong );
	const Vector vecChest( 0, 0, m_Mover.m_flHeight * 0.5f );
	for ( float flUp = MAX( flLength * ( 1.0f - tr.fraction ), kStepUp ); flUp < flLength - kLeastClimb; flUp += kStepUp )
	{
		const Vector vecAt = vecBottom + vecAlong * flUp;
		const int iBeside = NearestSquare( vecAt, kReach, kStepUp, kStepUp );
		if ( iBeside < 0 || iBeside == iHigh || !IsLadderClear( m_Squares[iBeside].Pos() + vecChest, vecAt + vecChest ) )
			continue;
		NewHop( iBeside, iHigh, DYNA_LADDER, vecAt, vecTop, vecTop.z );
		return;
	}
}

// ladders can be disabled or removed
void CDynamesh::LookForLadders( void )
{
#ifdef HL2_DLL
	unsigned int nOn = 1;
	for ( int i = 0; i < CFuncLadder::GetLadderCount(); i++ )
	{
		CFuncLadder *pLadder = CFuncLadder::GetLadder( i );
		nOn = nOn * 31 + ( ( pLadder && pLadder->IsEnabled() ) ? pLadder->entindex() + 1 : 0 );
	}
	if ( nOn != m_nLaddersOn )
	{
		m_nLaddersOn = nOn;
		m_bLaddersDue = true;
		UnlinkLostLadders();
	}
#endif
}

void CDynamesh::UnlinkLostLadders( void )
{
#ifdef HL2_DLL
	CUtlVector< Vector > tops;
	for ( int i = 0; i < CFuncLadder::GetLadderCount(); i++ )
	{
		CFuncLadder *pLadder = CFuncLadder::GetLadder( i );
		if ( pLadder && pLadder->IsEnabled() )
			pLadder->GetTopPosition( tops[tops.AddToTail()] );
	}

	const int nHops = m_Hops.Top();
	for ( int iHop = 0; iHop < nHops; iHop++ )
	{
		const DynaHop_t &hop = m_Hops[iHop];
		if ( !hop.m_bAlive || hop.m_nWay != DYNA_LADDER )
			continue;
		const Vector &vecTop = ( hop.m_vecTakeOff.z > hop.m_vecLand.z ) ? hop.m_vecTakeOff : hop.m_vecLand;
		bool bThere = false;
		for ( int i = 0; i < tops.Count() && !bThere; i++ )
			bThere = vecTop.DistToSqr( tops[i] ) < 4.0f;
		if ( !bThere )
			RemoveHop( iHop );
	}
#endif
}

void CDynamesh::LinkLadders( void )
{
#ifdef HL2_DLL
	const bool bSeed = ( m_nLadderPasses++ < kLadderPasses );
	for ( int i = 0; i < CFuncLadder::GetLadderCount(); i++ )
	{
		CFuncLadder *pLadder = CFuncLadder::GetLadder( i );
		if ( !pLadder || !pLadder->IsEnabled() )
			continue;

		Vector vecTop, vecBottom;
		pLadder->GetTopPosition( vecTop );
		pLadder->GetBottomPosition( vecBottom );
		int iHigh = LadderEnd( pLadder, vecTop, false );
		int iLow = LadderEnd( pLadder, vecBottom, false );

		if ( iHigh < 0 && iLow >= 0 && bSeed )
			iHigh = LadderEnd( pLadder, vecTop, true );
		else if ( iLow < 0 && iHigh >= 0 && bSeed )
			iLow = LadderEnd( pLadder, vecBottom, true );
		if ( iHigh < 0 )
			continue;
		if ( iLow < 0 )
		{
			LinkLadderAside( vecBottom, vecTop, iHigh );
			continue;
		}

		// closed hatch
		if ( !IsLadderClear( vecBottom, vecTop ) )
		{
			UnlinkLadder( iLow, iHigh );
			UnlinkLadder( iHigh, iLow );
			LinkLadderAside( vecBottom, vecTop, iHigh );
			continue;
		}

		NewHop( iLow, iHigh, DYNA_LADDER, vecBottom, vecTop, vecTop.z );
		NewHop( iHigh, iLow, DYNA_LADDER, vecTop, vecBottom, vecTop.z );
	}
#endif
}
