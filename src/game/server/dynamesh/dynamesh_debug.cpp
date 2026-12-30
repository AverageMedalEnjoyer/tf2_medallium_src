// Data for the client view, and console commands.

#include "cbase.h"
#include "dynamesh/dynamesh_internal.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

EXPOSE_SINGLE_INTERFACE_GLOBALVAR( CDynamesh, IDynameshView, DYNAMESH_VIEW_INTERFACE, g_Dynamesh );

int CDynamesh::BlockCount( void )
{
	return m_bActive ? m_UsedBlocks.Count() : 0;
}

bool CDynamesh::GetBlock( int iNth, DynaViewBlock_t &block )
{
	if ( !m_bActive || !m_UsedBlocks.IsValidIndex( iNth ) )
		return false;

	const DynaBlock_t *pBlock = m_pBlocks[m_UsedBlocks[iNth]];
	block.m_iBlock = m_UsedBlocks[iNth];
	block.m_nStamp = pBlock->m_nStamp;
	block.m_nSquares = pBlock->m_nSquares;

	const float flSide = DYNA_BLOCK_SIDE * DYNAMESH_SQUARE_SIZE;
	block.m_vecMins.Init( pBlock->m_nX * flSide - MAX_COORD_INTEGER, pBlock->m_nY * flSide - MAX_COORD_INTEGER, -MAX_COORD_INTEGER );
	block.m_vecMaxs.Init( block.m_vecMins.x + flSide, block.m_vecMins.y + flSide, MAX_COORD_INTEGER );
	return true;
}

void CDynamesh::ShowHop( int iHop, DynaViewHop_t &view )
{
	const DynaHop_t &hop = m_Hops[iHop];
	view.m_nWay = hop.m_nWay;
	view.m_vecPoint[0] = hop.m_vecTakeOff;
	view.m_vecPoint[3] = hop.m_vecLand;

	// on the thing itself, not where the box around the bot is
	trace_t tr;
	if ( hop.m_nWay != DYNA_LADDER && !m_Squares[hop.m_iTo].Swims() && Underfoot( hop.m_vecLand, m_Mover.m_flStep, tr ) )
		view.m_vecPoint[3].z = tr.endpos.z;

	// a drop starts where the box is past the edge, show the edge
	const DynaSquare_t &from = m_Squares[hop.m_iFrom];
	if ( hop.m_nWay != DYNA_LADDER && !from.Swims() && !Underfoot( hop.m_vecTakeOff, m_Mover.m_flStep, tr ) )
	{
		Vector vecBack = from.Pos() - hop.m_vecTakeOff;
		vecBack.z = 0.0f;
		const float flFar = MIN( VectorNormalize( vecBack ), DYNAMESH_SQUARE_SIZE );
		bool bFound = false;
		for ( float flBack = 2.0f; flBack <= flFar && !bFound; flBack += 2.0f )
			bFound = Underfoot( hop.m_vecTakeOff + vecBack * flBack, m_Mover.m_flStep, tr );

		// it only stands on the rim there
		Vector2D vecTouch;
		if ( !bFound && FindTouch( from.Pos(), vecTouch ) )
			bFound = Underfoot( from.Pos() + Vector( vecTouch.x, vecTouch.y, 0 ), m_Mover.m_flStep, tr );
		if ( bFound )
			view.m_vecPoint[0] = tr.endpos;
	}

	float flTop = hop.m_flOverZ + 4.0f;
	if ( hop.m_nWay == DYNA_DROP || hop.m_nWay == DYNA_LADDER || hop.m_nWay == DYNA_DOOR )
		flTop = hop.m_vecTakeOff.z;
	else if ( hop.m_flOverZ - hop.m_vecTakeOff.z <= m_Mover.m_flStep )
		flTop = hop.m_vecTakeOff.z + m_Mover.m_flJump;
	view.m_vecPoint[1].Init( view.m_vecPoint[0].x, view.m_vecPoint[0].y, flTop );
	view.m_vecPoint[2].Init( hop.m_vecLand.x, hop.m_vecLand.y, MAX( flTop, hop.m_vecLand.z ) );
	if ( hop.m_nWay == DYNA_LADDER )
		view.m_vecPoint[1] = view.m_vecPoint[2] = hop.m_vecLand;
	else if ( hop.m_nWay == DYNA_SWIM )
		view.m_vecPoint[1].z = view.m_vecPoint[2].z = hop.m_flOverZ;
}

int CDynamesh::GetSquares( int iBlock, DynaViewSquare_t *pSquares, int nMax )
{
	const DynaBlock_t *pBlock = m_bActive ? m_pBlocks[iBlock] : NULL;
	int nCount = 0;
	for ( int iColumn = 0; pBlock && iColumn < DYNA_BLOCK_COLUMNS; iColumn++ )
	{
		for ( int i = pBlock->m_iFirst[iColumn]; i >= 0 && nCount < nMax; i = m_Squares[i].m_iNext )
		{
			if ( !IsInPerch( m_Squares[i].Pos() ) )
				ShowSquare( i, pSquares[nCount++] );
		}
	}
	return nCount;
}

bool CDynamesh::Pick( const Vector &vecPoint, DynaViewPick_t &pick )
{
	const int iSquare = FindInColumn( ColumnOf( vecPoint.x ), ColumnOf( vecPoint.y ), vecPoint.z, 40.0f );
	if ( !m_bActive || iSquare < 0 )
		return false;

	const DynaSquare_t &square = m_Squares[iSquare];
	pick.m_iSquare = iSquare;
	pick.m_vecPos = square.Pos();
	pick.m_nTrouble = square.m_nTrouble;
	pick.m_bSwims = square.Swims();
	pick.m_bNoAir = ( square.m_nFlags & DYNA_SF_WATER ) != 0;
	ShowSquare( iSquare, pick.m_Square );

	pick.m_nNext = pick.m_nHops = pick.m_nHopsIn = 0;
	for ( int iSide = 0; iSide < DYNA_SIDES; iSide++ )
	{
		if ( square.m_iSide[iSide] >= 0 )
			pick.m_vecNext[pick.m_nNext++] = m_Squares[square.m_iSide[iSide]].Pos();
	}
	for ( int iHop = square.m_iHopsOut; iHop >= 0 && pick.m_nHops < DynaViewPick_t::MAX_HOPS; iHop = m_Hops[iHop].m_iNext )
		ShowHop( iHop, pick.m_Hop[pick.m_nHops++] );
	for ( int iHop = square.m_iHopsIn; iHop >= 0; iHop = m_Hops[iHop].m_iNextIn )
		pick.m_nHopsIn++;
	return true;
}

int CDynamesh::GetHops( int iBlock, DynaViewHop_t *pHops, int nMax )
{
	const DynaBlock_t *pBlock = m_bActive ? m_pBlocks[iBlock] : NULL;
	int nCount = 0;
	for ( int iColumn = 0; pBlock && iColumn < DYNA_BLOCK_COLUMNS; iColumn++ )
	{
		for ( int i = pBlock->m_iFirst[iColumn]; i >= 0; i = m_Squares[i].m_iNext )
		{
			for ( int iHop = m_Squares[i].m_iHopsOut; iHop >= 0 && nCount < nMax; iHop = m_Hops[iHop].m_iNext )
				ShowHop( iHop, pHops[nCount++] );
		}
	}
	return nCount;
}

int CDynamesh::RouteCount( void )
{
	return m_bActive ? m_Routes.Count() : 0;
}

int CDynamesh::GetRoute( int iNth, Vector *pPoints, int nMax )
{
	if ( !m_bActive || !m_Routes.IsValidIndex( iNth ) )
		return 0;

	// only active ones
	const CDynameshRoute *pRoute = m_Routes[iNth];
	if ( !pRoute->HasRoute() || gpGlobals->curtime - pRoute->m_flLastFollow > 0.5f )
		return 0;

	int nCount = 0;
	for ( int i = MAX( 0, pRoute->m_iStop - 1 ); i < pRoute->m_Stops.Count() && nCount < nMax - 3; i++ )
	{
		const DynaStop_t &stop = pRoute->m_Stops[i];
		if ( stop.m_nWay != DYNA_WALK && nCount )
		{
			const bool bLevel = ( stop.m_nWay == DYNA_DROP || stop.m_nWay == DYNA_DOOR );
			const bool bSwims = ( stop.m_nWay == DYNA_SWIM );
			const float flTop = bLevel ? stop.m_vecTakeOff.z : bSwims ? stop.m_flOverZ : MAX( stop.m_flOverZ, stop.m_vecTakeOff.z + m_Mover.m_flJump );
			pPoints[nCount++].Init( stop.m_vecTakeOff.x, stop.m_vecTakeOff.y, stop.m_vecTakeOff.z );
			pPoints[nCount++].Init( stop.m_vecTakeOff.x, stop.m_vecTakeOff.y, flTop );
			if ( stop.m_nWay != DYNA_LADDER )
				pPoints[nCount++].Init( stop.m_vecPos.x, stop.m_vecPos.y, bSwims ? flTop : MAX( flTop, stop.m_vecPos.z ) );
		}
		pPoints[nCount++] = stop.m_vecPos;
	}
	return nCount;
}

void CDynamesh::GetStats( DynaStats_t &stats )
{
	memset( &stats, 0, sizeof( stats ) );
	stats.m_bActive = m_bActive;
	if ( !m_bActive )
		return;

	stats.m_bScanning = m_bScanning;
	stats.m_nBots = m_nBots;
	stats.m_nSquares = m_Squares.Count();
	stats.m_nWaiting = ( m_Queue.Count() - m_iQueue ) + ( m_Again.Count() - m_iAgain );
	for ( int i = 0; i < DYNA_WAYS; i++ )
		stats.m_nHops[i] = m_nHopCount[i];
	stats.m_nTracked = m_Tracked.Count();
	stats.m_nRoutes = m_nSearches;
	stats.m_nBytes = sizeof( *this ) + m_Squares.Bytes() + m_Hops.Bytes() + m_UsedBlocks.Count() * sizeof( DynaBlock_t )
		+ m_nNodePages * 1024 * sizeof( DynaNode_t ) + ( m_Queue.NumAllocated() + m_Again.NumAllocated() ) * sizeof( int )
		+ m_Open.NumAllocated() * sizeof( DynaOpen_t ) + m_Tracked.NumAllocated() * sizeof( DynaTracked_t );
	stats.m_flScanTime = m_flScanTime + ( m_bScanning ? (float)( Plat_FloatTime() - m_flScanStarted ) : 0.0f );
	stats.m_flScanCost = m_flScanCost;
	stats.m_flAverage = m_flTickCost;
	stats.m_flWorst = m_flWorstTick;
	stats.m_flRouteCost = m_nSearches ? m_flSearchCost * 1000.0 / m_nSearches : 0.0f;
}

void CDynamesh::PrintStats( void )
{
	if ( !m_bActive )
	{
		Msg( "dynamesh: none, because there are no bots in the map (dynamesh %s)\n", cvar->FindVar( "dynamesh" )->GetString() );
		return;
	}

	DynaStats_t stats;
	GetStats( stats );
	int nGround[DYNA_GROUNDS] = { 0 };
	for ( int i = 0; i < m_Squares.Top(); i++ )
	{
		if ( m_Squares[i].IsAlive() )
			nGround[m_Squares[i].m_nGround]++;
	}

	Msg( "dynamesh: %d squares (%d flat, %d slope, %d stairs, %d crouch, %d hurt, %d water, %d under water), %d waiting\n", stats.m_nSquares, nGround[DYNA_FLAT], nGround[DYNA_SLOPE], nGround[DYNA_STAIRS], nGround[DYNA_CROUCH], nGround[DYNA_HURT], nGround[DYNA_WATER], nGround[DYNA_UNDERWATER], stats.m_nWaiting );
	Msg( "dynamesh: %d jumps, %d duck jumps, %d drops, %d ladder ways, %d ways through doors, %d up on the wind, %d to swim\n", stats.m_nHops[DYNA_JUMP], stats.m_nHops[DYNA_DUCKJUMP], stats.m_nHops[DYNA_DROP], stats.m_nHops[DYNA_LADDER], stats.m_nHops[DYNA_DOOR], stats.m_nHops[DYNA_WIND], stats.m_nHops[DYNA_SWIM] );
	Msg( "dynamesh: %s %.1f s, %.0f ms of work; %d squares looked at, %d traces\n", stats.m_bScanning ? "scanning for" : "scanning took", stats.m_flScanTime, stats.m_flScanCost, m_nExplored, m_nTraces );
	Msg( "dynamesh: %.3f ms a tick lately, %.3f at worst; %d things watched, %d routes at %.3f ms, %d bots, %d KB\n", stats.m_flAverage, stats.m_flWorst, stats.m_nTracked, stats.m_nRoutes, stats.m_flRouteCost, stats.m_nBots, stats.m_nBytes / 1024 );
	Msg( "dynamesh: a bot jumps %.0f, %.0f with its legs up, leaps %.0f, steps %.0f and drops %.0f, or %.0f if it has to\n", m_Mover.m_flJump, m_Mover.m_flJump + m_Mover.m_flDuckLift, m_flLeap, m_Mover.m_flStep, m_Mover.m_flSafeDrop, m_Mover.m_flMostDrop );
	Msg( "dynamesh: bots made %d jumps, %d duck jumps, %d drops, %d ladders and %d doors; they missed %d, %d, %d, %d and %d, and got stuck walking %d times\n", m_nMade[DYNA_JUMP], m_nMade[DYNA_DUCKJUMP], m_nMade[DYNA_DROP], m_nMade[DYNA_LADDER], m_nMade[DYNA_DOOR],
		m_nMissed[DYNA_JUMP], m_nMissed[DYNA_DUCKJUMP], m_nMissed[DYNA_DROP], m_nMissed[DYNA_LADDER], m_nMissed[DYNA_DOOR], m_nMissed[DYNA_WALK] );
	if ( stats.m_nHops[DYNA_SWIM] )
		Msg( "dynamesh: bots swam out of the water or under something %d times and missed %d times\n", m_nMade[DYNA_SWIM], m_nMissed[DYNA_SWIM] );

	int nEnds = 0, nNarrow = 0, nBeside = 0;
	for ( int i = 0; i < m_Hops.Top(); i++ )
	{
		const DynaHop_t &hop = m_Hops[i];
		if ( !hop.m_bAlive || ( hop.m_nWay != DYNA_JUMP && hop.m_nWay != DYNA_DUCKJUMP && hop.m_nWay != DYNA_SWIM ) || m_Squares[hop.m_iTo].Swims() )
			continue;
		trace_t tr;
		nEnds++;
		if ( Underfoot( hop.m_vecLand, m_Mover.m_flStep, tr ) )
			continue;
		Vector2D vecTouch;
		if ( FindTouch( hop.m_vecLand, vecTouch ) && vecTouch.Length() < 3.0f )
			nNarrow++;
		else
			nBeside++;
	}
	Msg( "dynamesh: %d jumps and swims end on something, %d of them on something narrow and %d beside it; moved over %d times\n", nEnds, nNarrow, nBeside, m_nMovedOver );
	if ( m_Winds.Count() )
		Msg( "dynamesh: %d winds too strong to walk against, and bots went up on one %d times and missed %d times\n", m_Winds.Count(), m_nMade[DYNA_WIND], m_nMissed[DYNA_WIND] );
}

// Where a missing link should be: the closest points between what each side can reach.
bool CDynamesh::SpreadOut( const Vector &vecFrom, bool bBackwards, CUtlVector< bool > &reached )
{
	reached.SetCount( m_Squares.Top() );
	FOR_EACH_VEC( reached, i )
		reached[i] = false;

	const int iFrom = NearestSquare( vecFrom, 128.0f );
	if ( iFrom < 0 )
		return false;

	CUtlVector< int > first, other, next;
	first.SetCount( m_Squares.Top() );
	FOR_EACH_VEC( first, i )
		first[i] = -1;
	DynaStep_t steps[DYNA_MOST_STEPS];
	for ( int iSquare = 0; iSquare < m_Squares.Top(); iSquare++ )
	{
		if ( !m_Squares[iSquare].IsAlive() || ( m_Squares[iSquare].m_nFlags & DYNA_SF_DEADLY ) )
			continue;
		const int nSteps = CollectSteps( iSquare, steps );
		for ( int i = 0; i < nSteps; i++ )
		{
			if ( m_Squares[steps[i].m_iTo].m_nFlags & DYNA_SF_DEADLY )
				continue;
			const int iAt = bBackwards ? steps[i].m_iTo : iSquare;
			next.AddToTail( first[iAt] );
			first[iAt] = other.AddToTail( bBackwards ? iSquare : steps[i].m_iTo );
		}
	}

	CUtlVector< int > open;
	open.AddToTail( iFrom );
	reached[iFrom] = true;
	while ( open.Count() )
	{
		const int iSquare = open.Tail();
		open.RemoveMultipleFromTail( 1 );
		for ( int i = first[iSquare]; i >= 0; i = next[i] )
		{
			if ( reached[other[i]] )
				continue;
			reached[other[i]] = true;
			open.AddToTail( other[i] );
		}
	}
	return true;
}

void CDynamesh::PrintGap( const Vector &vecFrom, const Vector &vecTo )
{
	CUtlVector< bool > here, there;
	if ( !m_bActive || !SpreadOut( vecFrom, false, here ) || !SpreadOut( vecTo, true, there ) )
	{
		Msg( "dynamesh: there's no mesh at one of the two\n" );
		return;
	}
	if ( here[NearestSquare( vecTo, 128.0f )] )
	{
		Msg( "dynamesh: there's a way from %.0f %.0f %.0f to %.0f %.0f %.0f\n", vecFrom.x, vecFrom.y, vecFrom.z, vecTo.x, vecTo.y, vecTo.z );
		return;
	}

	const int kFar = 12;		// squares
	const int kMost = 5;
	Vector vecOne[kMost], vecOther[kMost];
	float flApart[kMost];
	int nGaps = 0;
	FOR_EACH_VEC( there, i )
	{
		if ( !there[i] || here[i] || !m_Squares[i].IsAlive() )
			continue;

		const Vector vecPos = m_Squares[i].Pos();
		float flBest = FLT_MAX;
		Vector vecBest;
		for ( int nY = m_Squares[i].m_nY - kFar; nY <= m_Squares[i].m_nY + kFar; nY++ )
		{
			for ( int nX = m_Squares[i].m_nX - kFar; nX <= m_Squares[i].m_nX + kFar; nX++ )
			{
				for ( int iOther = FirstInColumn( nX, nY ); iOther >= 0; iOther = m_Squares[iOther].m_iNext )
				{
					const float flDist = m_Squares[iOther].Pos().DistTo( vecPos );
					if ( here[iOther] && flDist < flBest )
					{
						flBest = flDist;
						vecBest = m_Squares[iOther].Pos();
					}
				}
			}
		}
		if ( flBest == FLT_MAX )
			continue;

		int iPut = nGaps;
		for ( int n = 0; n < nGaps; n++ )
		{
			if ( vecOther[n].DistTo( vecPos ) < 200.0f )
			{
				iPut = ( flBest < flApart[n] ) ? n : -1;
				break;
			}
		}
		if ( iPut == kMost )
		{
			iPut = 0;
			for ( int n = 1; n < kMost; n++ )
			{
				if ( flApart[n] > flApart[iPut] )
					iPut = n;
			}
			if ( flApart[iPut] <= flBest )
				iPut = -1;
		}
		if ( iPut < 0 )
			continue;
		vecOne[iPut] = vecBest;
		vecOther[iPut] = vecPos;
		flApart[iPut] = flBest;
		nGaps = MAX( nGaps, iPut + 1 );
	}

	Msg( "dynamesh: no way from %.0f %.0f %.0f to %.0f %.0f %.0f. The two sides are closest at:\n", vecFrom.x, vecFrom.y, vecFrom.z, vecTo.x, vecTo.y, vecTo.z );
	for ( int n = 0; n < nGaps; n++ )
		Msg( "  %.0f %.0f %.0f and %.0f %.0f %.0f, %.0f apart\n", vecOne[n].x, vecOne[n].y, vecOne[n].z, vecOther[n].x, vecOther[n].y, vecOther[n].z, flApart[n] );
	if ( !nGaps )
		Msg( "  nowhere near each other\n" );
}

void CDynamesh::PrintAround( const Vector &vecPos )
{
	static const char *s_pszWays[] = { "walk", "jump", "duck jump", "drop", "ladder", "door", "wind", "swim" };
	COMPILE_TIME_ASSERT( ARRAYSIZE( s_pszWays ) == DYNA_WAYS );

	for ( int i = 0; i < m_Squares.Top(); i++ )
	{
		const DynaSquare_t &square = m_Squares[i];
		if ( !square.IsAlive() || ( square.Pos() - vecPos ).Length2D() > 60.0f || fabsf( square.m_flZ - vecPos.z ) > 40.0f )
			continue;

		Msg( "  %.0f %.0f %.0f, flags %x, next to it", square.X(), square.Y(), square.m_flZ, square.m_nFlags );
		for ( int iSide = 0; iSide < DYNA_SIDES; iSide++ )
		{
			if ( square.m_iSide[iSide] >= 0 )
				Msg( " (%.0f %.0f %.0f)", m_Squares[square.m_iSide[iSide]].X(), m_Squares[square.m_iSide[iSide]].Y(), m_Squares[square.m_iSide[iSide]].m_flZ );
		}
		Msg( "\n" );
		for ( int iHop = square.m_iHopsOut; iHop >= 0; iHop = m_Hops[iHop].m_iNext )
		{
			const DynaHop_t &hop = m_Hops[iHop];
			Msg( "    %s from %.0f %.0f %.0f to %.0f %.0f %.0f, over %.0f\n", s_pszWays[hop.m_nWay], hop.m_vecTakeOff.x, hop.m_vecTakeOff.y, hop.m_vecTakeOff.z, hop.m_vecLand.x, hop.m_vecLand.y, hop.m_vecLand.z, hop.m_flOverZ );
		}
	}
}

CON_COMMAND( dynamesh_look, "dynamesh_look <x> <y> <z>: lists the squares round there." )
{
	if ( UTIL_IsCommandIssuedByServerAdmin() && args.ArgC() >= 4 )
		g_Dynamesh.PrintAround( Vector( atof( args[1] ), atof( args[2] ), atof( args[3] ) ) );
}

CON_COMMAND( dynamesh_gap, "dynamesh_gap <x> <y> <z> [from <x> <y> <z>]: finds out why the first bot can't get there." )
{
	if ( !UTIL_IsCommandIssuedByServerAdmin() || args.ArgC() < 4 )
		return;
	if ( args.ArgC() >= 8 )
	{
		g_Dynamesh.PrintGap( Vector( atof( args[5] ), atof( args[6] ), atof( args[7] ) ), Vector( atof( args[1] ), atof( args[2] ), atof( args[3] ) ) );
		return;
	}
	for ( int i = 1; i <= gpGlobals->maxClients; i++ )
	{
		CBasePlayer *pPlayer = UTIL_PlayerByIndex( i );
		if ( !pPlayer || !pPlayer->IsBot() || !pPlayer->IsAlive() )
			continue;
		g_Dynamesh.PrintGap( pPlayer->GetAbsOrigin(), Vector( atof( args[1] ), atof( args[2] ), atof( args[3] ) ) );
		return;
	}
}

CON_COMMAND( dynamesh_stats, "Prints how big the bots' mesh is and what it costs." )
{
	if ( UTIL_IsCommandIssuedByServerAdmin() )
		g_Dynamesh.PrintStats();
}

CON_COMMAND( dynamesh_rebuild, "Throws the bots' mesh away and starts over." )
{
	if ( UTIL_IsCommandIssuedByServerAdmin() )
		g_Dynamesh.Rebuild();
}
