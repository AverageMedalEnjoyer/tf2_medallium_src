// A*, one route at a time, spread over ticks.

#include "cbase.h"
#include "dynamesh/dynamesh_internal.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static const int kNodesPerPage = 1024;

// squares between clock checks
static const int kSquaresAtOnce = 32;

// extra cost, in units of distance
static const float kJumpPrice = 60.0f;
static const float kDuckJumpPrice = 110.0f;
static const float kCrouchPrice = 0.8f;		// per unit
static const float kDropPrice = 24.0f;
static const float kLadderPrice = 120.0f;
static const float kDoorPrice = 50.0f;
static const float kWindPrice = 150.0f;
static const float kSwimPrice = 40.0f;
static const float kWetPrice = 0.5f;		// per unit
static const float kUnderPrice = 1.5f;
static const float kBreath = 8.0f;			// secs, it starts to hurt after 12
static const float kLeftForGoal = 2.0f;		// air left when it has to go up
static const float kSwimSpeed = 0.8f;
static const float kNowhereToWait = 1000000.0f;
static const float kLoosePrice = 500.0f;
static const float kFailedPrice = 300.0f;
static const int kDeathCounts = 4;
static const float kHurtPrice = 600.0f;
static const float kHardDropPrice = 1000.0f;
static const float kSlopePrice = 250.0f;		// can slide off again

// unreachable goal: only climb or drop down if it gets this much closer
static const float kWorthClimbing = 64.0f;
static const float kWorthFalling = 400.0f;

static const int kMostStops = 4096;

// leans towards the goal, or the big maps take too long
static const float kHurry = 1.15f;

// already somewhere it isn't allowed, so any way out will do
static const float kTrespassing = 8.0f;

DynaNode_t &CDynamesh::Node( int iSquare )
{
	const int iPage = iSquare / kNodesPerPage;
	while ( m_nNodePages <= iPage )
	{
		m_pNodes[m_nNodePages] = new DynaNode_t[kNodesPerPage];
		memset( m_pNodes[m_nNodePages], 0, sizeof( DynaNode_t ) * kNodesPerPage );
		m_nNodePages++;
	}
	return m_pNodes[iPage][iSquare % kNodesPerPage];
}

void Dyna_HeapPush( CUtlVector< DynaOpen_t > &heap, int iSquare, float flTotal )
{
	int i = heap.AddToTail();
	while ( i > 0 )
	{
		const int iAbove = ( i - 1 ) >> 1;
		if ( heap[iAbove].m_flTotal <= flTotal )
			break;
		heap[i] = heap[iAbove];
		i = iAbove;
	}
	heap[i].m_flTotal = flTotal;
	heap[i].m_iSquare = iSquare;
}

int Dyna_HeapPop( CUtlVector< DynaOpen_t > &heap )
{
	const int iSquare = heap[0].m_iSquare;
	const DynaOpen_t last = heap.Tail();
	heap.RemoveMultipleFromTail( 1 );
	const int nCount = heap.Count();
	for ( int i = 0; nCount; )
	{
		int iBelow = i * 2 + 1;
		if ( iBelow + 1 < nCount && heap[iBelow + 1].m_flTotal < heap[iBelow].m_flTotal )
			iBelow++;
		if ( iBelow >= nCount || heap[iBelow].m_flTotal >= last.m_flTotal )
		{
			heap[i] = last;
			break;
		}
		heap[i] = heap[iBelow];
		i = iBelow;
	}
	return iSquare;
}

void CDynamesh::PurgeSearch( void )
{
	m_pSearching = NULL;
	m_Asking.Purge();
	while ( m_Reaching.Count() )
		m_Reaching.Tail()->Clear();
	for ( int i = 0; i < m_Routes.Count(); i++ )
	{
		m_Routes[i]->m_bListed = false;
		m_Routes[i]->Clear();
	}
	m_Routes.Purge();

	m_Open.Purge();
	for ( int i = 0; i < m_nNodePages; i++ )
		delete[] m_pNodes[i];
	m_nNodePages = 0;
	m_nSearch = 0;
}

void CDynamesh::Ask( CDynameshRoute *pRoute )
{
	if ( pRoute != m_pSearching && m_Asking.Find( pRoute ) < 0 )
		m_Asking.AddToTail( pRoute );
}

void CDynamesh::Forget( CDynameshRoute *pRoute )
{
	if ( m_pSearching == pRoute )
		m_pSearching = NULL;
	m_Asking.FindAndRemove( pRoute );
}

float CDynamesh::PriceOf( const DynaSquare_t &square ) const
{
	float flPrice = 1.0f + 0.5f * MIN( (int)square.m_nTrouble, 10 );
	if ( square.m_nFlags & DYNA_SF_CROUCH )
		flPrice += kCrouchPrice;
	if ( square.m_nFlags & DYNA_SF_WATER )
		flPrice += kUnderPrice;
	else if ( square.Swims() )
		flPrice += kWetPrice;
	if ( square.m_nFlags & DYNA_SF_HURT )
		flPrice += 20.0f;

	// stay off walls and edges
	if ( ( square.m_iSide[0] | square.m_iSide[1] | square.m_iSide[2] | square.m_iSide[3] ) < 0 )
		flPrice += 0.25f;
	return flPrice;
}

// heuristic, never overestimates
float CDynamesh::Guess( const DynaSquare_t &square ) const
{
	const float flX = fabsf( square.X() - m_vecSearchGoal.x );
	const float flY = fabsf( square.Y() - m_vecSearchGoal.y );
	const float flFlat = MAX( flX, flY ) + 0.4142f * MIN( flX, flY );
	return MAX( flFlat, fabsf( square.m_flZ - m_vecSearchGoal.z ) );
}

bool CDynamesh::IsOneWay( const DynaHop_t &hop )
{
	if ( hop.m_nWay == DYNA_LADDER || hop.m_nWay == DYNA_WIND || hop.m_nWay == DYNA_SWIM )
		return false;

	// doors and windows can have a drop behind them too
	const float flUp = m_Squares[hop.m_iTo].Swims() ? m_Mover.m_flHeight * DYNA_FLOAT + SwimOut() : m_Mover.m_flJump + m_Mover.m_flDuckLift;
	return m_Squares[hop.m_iFrom].m_flZ - m_Squares[hop.m_iTo].m_flZ > flUp;
}

// only a route back can tell for sure
bool CDynamesh::MayBeOneWay( const DynaHop_t &hop )
{
	return hop.m_bGap || hop.m_nWay == DYNA_WIND || ( hop.m_nWay != DYNA_LADDER && hop.m_nWay != DYNA_SWIM && m_Squares[hop.m_iFrom].m_flZ - m_Squares[hop.m_iTo].m_flZ > m_Mover.m_flStep * 1.5f );
}

void CDynamesh::ListSwims( CUtlVector< DynaDrop_t > &swims )
{
	swims.RemoveAll();
	for ( int i = 0; i < m_Hops.Top(); i++ )
	{
		const DynaHop_t &hop = m_Hops[i];
		if ( hop.m_bAlive && !hop.m_bHurt && hop.m_nWay == DYNA_SWIM )
		{
			DynaDrop_t swim = { hop.m_vecTakeOff, hop.m_vecLand };
			swims.AddToTail( swim );
		}
	}
}

void CDynamesh::ListDrops( CUtlVector< DynaDrop_t > &drops )
{
	drops.RemoveAll();
	for ( int i = 0; i < m_Hops.Top(); i++ )
	{
		const DynaHop_t &hop = m_Hops[i];
		if ( hop.m_bAlive && !hop.m_bHurt && IsOneWay( hop ) )
		{
			DynaDrop_t drop = { hop.m_vecTakeOff, hop.m_vecLand };
			drops.AddToTail( drop );
		}
	}
}

void CDynamesh::Reach( int iSquare, int iFrom, int iHop, float flCost, float flLong, float flNoAir )
{
	if ( ( m_Squares[iSquare].m_nFlags & DYNA_SF_DEADLY ) && iFrom >= 0 )
		return;

	DynaNode_t &node = Node( iSquare );
	if ( ( node.m_nStamp >> DYNA_NODE_BITS ) == m_nSearch && ( ( node.m_nStamp & DYNA_NODE_DONE ) || node.m_flCost <= flCost ) )
		return;

	unsigned int nPast = ( iFrom >= 0 ) ? ( Node( iFrom ).m_nStamp & ( DYNA_NODE_CLIMBED | DYNA_NODE_FELL ) ) : 0;
	if ( iHop >= 0 )
	{
		const DynaHop_t &hop = m_Hops[iHop];
		if ( hop.m_nWay == DYNA_JUMP || hop.m_nWay == DYNA_DUCKJUMP )
			nPast |= DYNA_NODE_CLIMBED;
		else if ( IsOneWay( hop ) )
			nPast |= DYNA_NODE_FELL;
	}

	node.m_flCost = flCost;
	node.m_flLong = flLong;
	node.m_flNoAir = flNoAir;
	node.m_iFrom = iFrom;
	node.m_iHop = iHop;
	node.m_nStamp = ( m_nSearch << DYNA_NODE_BITS ) | nPast;

	// closest so far. Height counts double, or the floor below would win.
	const float flLeft = Guess( m_Squares[iSquare] );
	const float flNear = flLeft + fabsf( m_Squares[iSquare].m_flZ - m_vecSearchGoal.z )
		+ ( ( nPast & DYNA_NODE_CLIMBED ) ? kWorthClimbing : 0.0f ) + ( ( nPast & DYNA_NODE_FELL ) ? kWorthFalling : 0.0f )
		+ ( ( m_Squares[iSquare].m_nFlags & DYNA_SF_BLOWN ) ? kNowhereToWait : 0.0f );
	if ( flNear < m_flSearchNearest && !( m_Squares[iSquare].m_nFlags & DYNA_SF_WATER ) )
	{
		m_flSearchNearest = flNear;
		m_iSearchNearest = iSquare;
	}

	// duplicates get skipped later
	Dyna_HeapPush( m_Open, iSquare, m_bSearchForAir ? flCost : flCost + flLeft * kHurry );
}

float CDynamesh::TasteOf( int iSquare )
{
	DynaNode_t &node = Node( iSquare );
	if ( node.m_nTasted != m_nSearch )
	{
		const DynaSquare_t &square = m_Squares[iSquare];
		node.m_nTasted = m_nSearch;
		node.m_flTaste = IsInPerchOf( m_pSearching->m_Rider.m_iPlayer, square.Pos() ) ? -1.0f : m_pHost->TasteOf( m_pSearching->m_Rider, iSquare, square.m_nSerial, square.Pos() );
	}
	return node.m_flTaste;
}

int CDynamesh::CollectSteps( int iSquare, DynaStep_t *pSteps, const DynaRider_t *pRider )
{
	const DynaSquare_t &square = m_Squares[iSquare];
	int nSteps = 0;
	for ( int iSide = 0; iSide < DYNA_SIDES; iSide++ )
	{
		const int iNext = square.m_iSide[iSide];
		if ( iNext < 0 )
			continue;
		DynaStep_t &step = pSteps[nSteps++];
		step.m_iTo = iNext;
		step.m_iHop = -1;
		step.m_flCost = DYNAMESH_SQUARE_SIZE * ( PriceOf( m_Squares[iNext] ) + ( ( square.m_nLow & ( 1 << iSide ) ) ? kCrouchPrice : 0.0f ) );
		step.m_flLong = DYNAMESH_SQUARE_SIZE * ( ( ( square.m_nLow & ( 1 << iSide ) ) || ( m_Squares[iNext].m_nFlags & DYNA_SF_CROUCH ) ) ? 1.0f + kCrouchPrice : 1.0f );

		// diagonal, both sides open
		const int iTurn = ( iSide + 1 ) & 3;
		const int iOther = square.m_iSide[iTurn];
		if ( iOther < 0 )
			continue;
		const int iCorner = m_Squares[iNext].m_iSide[iTurn];
		if ( iCorner >= 0 && iCorner == m_Squares[iOther].m_iSide[iSide] )
		{
			DynaStep_t &across = pSteps[nSteps++];
			across.m_iTo = iCorner;
			across.m_iHop = -1;
			across.m_flCost = DYNAMESH_SQUARE_SIZE * 1.4142f * PriceOf( m_Squares[iCorner] );
			across.m_flLong = DYNAMESH_SQUARE_SIZE * 1.4142f * ( ( m_Squares[iCorner].m_nFlags & DYNA_SF_CROUCH ) ? 1.0f + kCrouchPrice : 1.0f );
		}
	}

	for ( int iHop = square.m_iHopsOut; iHop >= 0 && nSteps < DYNA_MOST_STEPS; iHop = m_Hops[iHop].m_iNext )
	{
		const DynaHop_t &hop = m_Hops[iHop];
		if ( !CanTake( hop, pRider ) )
			continue;
		const DynaSquare_t &there = m_Squares[hop.m_iTo];
		const float flFlat = Vector2D( there.X() - square.X(), there.Y() - square.Y() ).Length();
		float flCost = flFlat * PriceOf( there );
		const float flJustThere = flCost;
		switch ( hop.m_nWay )
		{
		case DYNA_JUMP:		flCost += kJumpPrice; break;
		case DYNA_DUCKJUMP:	flCost += kDuckJumpPrice; break;
		case DYNA_DROP:		flCost += kDropPrice + 0.25f * ( square.m_flZ - there.m_flZ ); break;
		case DYNA_LADDER:	flCost += kLadderPrice + 1.5f * fabsf( square.m_flZ - there.m_flZ ); break;
		case DYNA_DOOR:		flCost += kDoorPrice; break;
		case DYNA_SWIM:		flCost += kSwimPrice + fabsf( square.m_flZ - hop.m_flOverZ ) + fabsf( there.m_flZ - hop.m_flOverZ ); break;
		case DYNA_WIND:
			// hovering is slow
			flCost += kWindPrice + ( hop.m_vecTakeOff - square.Pos() ).Length2D() + ( hop.m_vecLand - hop.m_vecTakeOff ).Length2D() * 6.0f;
			break;
		}
		const float flLong = flFlat + flCost - flJustThere;
		if ( hop.m_nWay != DYNA_LADDER && hop.m_nWay != DYNA_DOOR && there.m_nGround == DYNA_SLOPE && square.m_nGround != DYNA_SLOPE )
			flCost += kSlopePrice;
		if ( hop.m_bHurt )
			flCost += kHurtPrice;
		if ( hop.m_bLoose )
			flCost += kLoosePrice;
		if ( square.m_flZ - there.m_flZ > m_Mover.m_flSafeDrop && hop.m_nWay != DYNA_LADDER && !there.Swims() )
			flCost += kHardDropPrice;

		DynaStep_t &step = pSteps[nSteps++];
		step.m_iTo = hop.m_iTo;
		step.m_iHop = iHop;
		step.m_flCost = flCost + kFailedPrice * hop.m_nFailed * hop.m_nFailed;
		step.m_flLong = flLong;
	}
	return nSteps;
}

bool CDynamesh::StartSearch( CDynameshRoute *pRoute )
{
	const int iPlayer = pRoute->m_Rider.m_iPlayer;
	const int iPerch = PerchUnder( iPlayer, pRoute->m_vecAskedFrom );

	// it swims up first
	Vector vecFrom = pRoute->m_vecAskedFrom;
	float flFloats;
	if ( FloatsAt( vecFrom, flFloats ) )
		vecFrom.z = MAX( vecFrom.z, flFloats );
	int iStart = ( iPerch >= 0 ) ? iPerch : NearestSquare( vecFrom, 48.0f, 24.0f, 32.0f );
	if ( iPerch < 0 && ( iStart < 0 || ( pRoute->m_vecSeeded.DistTo( pRoute->m_vecAskedFrom ) > 16.0f && IsBlocked( vecFrom, m_Squares[iStart].Pos(), 8.0f ) ) ) )
	{
		// new spot, or the wrong side of a railing. Scan it first.
		pRoute->m_vecSeeded = pRoute->m_vecAskedFrom;
		const int iNew = Seed( vecFrom ) ? NearestSquare( vecFrom, 48.0f, 24.0f, 32.0f ) : -1;
		if ( iNew >= 0 && iNew != iStart )
		{
			pRoute->Answer( false, false );
			pRoute->m_flNextAsk = gpGlobals->curtime + 0.2f;
			return false;
		}
		if ( iStart < 0 )
			iStart = NearestSquare( vecFrom, 128.0f, 24.0f, 96.0f );
	}
	if ( iStart < 0 )
	{
		pRoute->Answer( false, false );
		return false;
	}

	// goal might be in the air or on something
	m_iSearchGoal = PerchUnder( iPlayer, pRoute->m_vecAskedGoal );
	if ( m_iSearchGoal < 0 )
		m_iSearchGoal = NearestSquare( BesidePerch( iPlayer, pRoute->m_vecAskedGoal, pRoute->m_vecAskedFrom ), 48.0f, 32.0f, 96.0f );
	if ( m_iSearchGoal < 0 )
	{
		Seed( pRoute->m_vecAskedGoal );
		m_iSearchGoal = NearestSquare( pRoute->m_vecAskedGoal, 256.0f, 72.0f, 200.0f );
	}
	if ( m_iSearchGoal < 0 )
	{
		pRoute->Answer( false, false );
		return false;
	}

	m_pSearching = pRoute;
	m_bSearchCalm = !WindAt( pRoute->m_vecAskedFrom );
	const float flSwimSpeed = kSwimSpeed * ( pRoute->m_Rider.m_flSpeed > 0.0f ? pRoute->m_Rider.m_flSpeed : m_Mover.m_flSpeed );
	CBasePlayer *pPlayer = UTIL_PlayerByIndex( iPlayer );
	float flAir = kBreath;
	if ( pPlayer && ( m_Squares[iStart].m_nFlags & DYNA_SF_WATER ) )
		flAir = clamp( pPlayer->PlayerDrownTime() - gpGlobals->curtime - kLeftForGoal, 0.0f, kBreath );
	m_flSearchBreath = kBreath * flSwimSpeed;
	m_flSearchHeld = ( kBreath - flAir ) * flSwimSpeed;
	m_vecSearchGoal = m_Squares[m_iSearchGoal].Pos();
	m_flThisSearch = 0.0;
	m_pHost->StartTasting( pRoute->m_Rider );
	SearchFrom( iStart, false, flAir <= 0.0f || pRoute->m_bGasps );
	return true;
}

void CDynamesh::SearchFrom( int iStart, bool bRuns, bool bForAir )
{
	m_nSearch++;
	m_Open.RemoveAll();
	m_flSearchNearest = FLT_MAX;
	m_iSearchStart = m_iSearchNearest = iStart;
	m_bSearchRuns = bRuns;
	m_bSearchForAir = bForAir;
	Reach( iStart, -1, -1, 0.0f, 0.0f, m_flSearchHeld );
}

// until the time is up
bool CDynamesh::SearchSome( double flUntil )
{
	double flFrom = Plat_FloatTime();
	DynaStep_t steps[DYNA_MOST_STEPS];
	for ( ;; )
	{
		if ( !m_pSearching )
		{
			if ( !m_Asking.Count() )
				return true;
			CDynameshRoute *pRoute = m_Asking[0];
			m_Asking.Remove( 0 );
			if ( !StartSearch( pRoute ) )
				continue;
		}

		int iReached = -1;
		bool bStuck = false;
		for ( int n = 0; n < kSquaresAtOnce; n++ )
		{
			if ( !m_Open.Count() )
			{
				bStuck = true;
				break;
			}

			const int iSquare = Dyna_HeapPop( m_Open );
			DynaNode_t &node = Node( iSquare );
			if ( ( node.m_nStamp & DYNA_NODE_DONE ) || !m_Squares[iSquare].IsAlive() )
				continue;
			node.m_nStamp |= DYNA_NODE_DONE;
			if ( m_bSearchForAir ? !( m_Squares[iSquare].m_nFlags & DYNA_SF_WATER ) : iSquare == m_iSearchGoal )
			{
				iReached = iSquare;
				break;
			}

			const int nSteps = CollectSteps( iSquare, steps, &m_pSearching->m_Rider );
			for ( int i = 0; i < nSteps; i++ )
			{
				if ( steps[i].m_iHop >= 0 && m_pSearching->m_bComeBack && IsOneWay( m_Hops[steps[i].m_iHop] ) )
					continue;
				if ( steps[i].m_iHop >= 0 && m_pSearching->m_bNoLeaps && m_Hops[steps[i].m_iHop].m_bGap )
					continue;
				const bool bLadder = steps[i].m_iHop >= 0 && m_Hops[steps[i].m_iHop].m_nWay == DYNA_LADDER;
				if ( IsBlownAway( iSquare, steps[i].m_iTo, m_bSearchRuns ? 0.0f : node.m_flLong + steps[i].m_flLong, bLadder, m_bSearchCalm && iSquare == m_iSearchStart ) )
					continue;
				const DynaSquare_t &there = m_Squares[steps[i].m_iTo];
				const bool bNoAir = ( there.m_nFlags & DYNA_SF_WATER ) != 0;
				float flNoAir = ( bNoAir || ( m_Squares[iSquare].Swims() && there.Swims() ) ) ? node.m_flNoAir + steps[i].m_flLong : 0.0f;
				if ( flNoAir > m_flSearchBreath && !m_bSearchForAir )
					continue;
				if ( !bNoAir )
					flNoAir = 0.0f;
				float flTaste = TasteOf( steps[i].m_iTo );
				if ( flTaste < 0.0f )
				{
					if ( TasteOf( iSquare ) >= 0.0f )
						continue;
					flTaste = kTrespassing;
				}
				Reach( steps[i].m_iTo, iSquare, steps[i].m_iHop, node.m_flCost + steps[i].m_flCost * flTaste, node.m_flLong + steps[i].m_flLong, flNoAir );
			}
		}

		const double flNow = Plat_FloatTime();
		m_flThisSearch += flNow - flFrom;
		flFrom = flNow;
		if ( iReached >= 0 )
			FinishSearch( iReached, m_bSearchForAir );
		else if ( bStuck && !m_bSearchRuns && !m_bSearchCalm && m_Squares[m_iSearchStart].IsAlive() && ( m_Squares[m_iSearchStart].m_nFlags & DYNA_SF_BLOWN ) && ( m_Squares[m_iSearchNearest].m_nFlags & DYNA_SF_BLOWN ) )
			SearchFrom( m_iSearchStart, true, false );		// too late to leave the wind, go through
		else if ( bStuck && !m_bSearchForAir && m_Squares[m_iSearchStart].IsAlive() && ( m_Squares[m_iSearchNearest].m_nFlags & DYNA_SF_WATER ) )
			SearchFrom( m_iSearchStart, m_bSearchRuns, true );
		else if ( bStuck )
			FinishSearch( m_iSearchNearest, !IsBeside( m_iSearchNearest, m_pSearching->m_vecAskedGoal ) );
		if ( flNow >= flUntil )
			return false;
	}
}

bool CDynamesh::IsBeside( int iSquare, const Vector &vecPoint )
{
	static const float kAtHand = 64.0f;
	static const float kThick = 32.0f;

	const Vector vecStand = m_Squares[iSquare].Pos();
	const float flHigher = vecPoint.z - vecStand.z;
	if ( flHigher < -8.0f || flHigher > m_Mover.m_flHeight || ( vecPoint - vecStand ).Length2D() > kAtHand )
		return false;

	trace_t tr;
	Sweep( Vector( vecStand.x, vecStand.y, MAX( vecPoint.z, vecStand.z + 1.0f ) ), vecPoint, 1.0f, tr );
	return !tr.startsolid && ( tr.endpos - vecPoint ).Length2D() < kThick;
}

void CDynamesh::FinishSearch( int iReached, bool bPartial )
{
	CDynameshRoute *pRoute = m_pSearching;
	m_pSearching = NULL;
	m_flSearchCost += m_flThisSearch;
	m_nSearches++;

	// map changed during the search
	int nStops = 0;
	bool bBroken = false;
	for ( int i = iReached; i >= 0 && !bBroken; i = Node( i ).m_iFrom )
	{
		const DynaNode_t &node = Node( i );
		bBroken = !m_Squares[i].IsAlive() || ( node.m_nStamp >> DYNA_NODE_BITS ) != m_nSearch || ++nStops > kMostStops;
		if ( node.m_iHop >= 0 && ( !m_Hops[node.m_iHop].m_bAlive || m_Hops[node.m_iHop].m_iTo != i ) )
			bBroken = true;
	}
	if ( bBroken )
	{
		m_Asking.AddToTail( pRoute );
		return;
	}

	pRoute->m_bRuns = m_bSearchRuns;
	pRoute->m_bForAir = m_bSearchForAir;
	pRoute->m_Stops.SetCount( nStops );
	int iStop = nStops;
	for ( int i = iReached; i >= 0; i = Node( i ).m_iFrom )
	{
		const DynaNode_t &node = Node( i );
		const DynaSquare_t &square = m_Squares[i];
		DynaStop_t &stop = pRoute->m_Stops[--iStop];
		stop.m_vecPos = square.Pos();
		stop.m_iSquare = i;
		stop.m_nSerial = square.m_nSerial;
		stop.m_bCrouch = NeedsCrouch( ( node.m_iHop < 0 ) ? node.m_iFrom : -1, i );
		stop.m_iHop = node.m_iHop;
		stop.m_bSwims = square.Swims();
		stop.m_bHole = false;
		stop.m_bBrink = false;
		if ( node.m_iHop >= 0 )
		{
			const DynaHop_t &hop = m_Hops[node.m_iHop];
			stop.m_nWay = hop.m_nWay;
			stop.m_bHole = hop.m_bHole;
			stop.m_vecTakeOff = hop.m_vecTakeOff;
			stop.m_vecLand = hop.m_vecLand;
			stop.m_flOverZ = hop.m_flOverZ;

			// straight through the door
			if ( hop.m_nWay == DYNA_DOOR )
				stop.m_vecPos = hop.m_vecLand;
		}
		else
		{
			stop.m_nWay = DYNA_WALK;
			stop.m_vecTakeOff = stop.m_vecLand = stop.m_vecPos;
			stop.m_flOverZ = square.m_flZ;
		}
	}
	pRoute->Answer( true, bPartial );
}

bool CDynamesh::IsWay( const DynaStop_t &from, const DynaStop_t &to )
{
	if ( !IsSquare( from.m_iSquare, from.m_nSerial ) || !IsSquare( to.m_iSquare, to.m_nSerial ) )
		return false;

	if ( to.m_nWay == DYNA_WALK )
		return StepOver( from.m_iSquare, m_Squares[to.m_iSquare].m_nX, m_Squares[to.m_iSquare].m_nY ) == to.m_iSquare;

	for ( int iHop = m_Squares[from.m_iSquare].m_iHopsOut; iHop >= 0; iHop = m_Hops[iHop].m_iNext )
	{
		if ( m_Hops[iHop].m_iTo == to.m_iSquare && m_Hops[iHop].m_nWay == to.m_nWay )
			return true;
	}
	return false;
}

bool CDynamesh::IsBlown( const DynaStop_t &stop ) const
{
	return IsSquare( stop.m_iSquare, stop.m_nSerial ) && ( m_Squares[stop.m_iSquare].m_nFlags & DYNA_SF_BLOWN );
}

// Bot couldn't get there: make it more expensive and check it again.
void CDynamesh::BlameStop( const DynaStop_t *pFrom, const DynaStop_t &stop, bool bDied )
{
	const int nTimes = bDied ? kDeathCounts : 1;
	m_nMissed[stop.m_nWay]++;
	DevMsg( "dynamesh: a bot %s %.0f %.0f %.0f, way %d from %.0f %.0f %.0f\n", bDied ? "died on the way to" : "didn't make it to", stop.m_vecPos.x, stop.m_vecPos.y, stop.m_vecPos.z, stop.m_nWay, stop.m_vecTakeOff.x, stop.m_vecTakeOff.y, stop.m_vecTakeOff.z );
	if ( !IsSquare( stop.m_iSquare, stop.m_nSerial ) )
		return;

	if ( stop.m_nWay == DYNA_WALK )
	{
		DynaSquare_t &square = m_Squares[stop.m_iSquare];
		square.m_nTrouble = MIN( square.m_nTrouble + 2 * nTimes, 20 );
		Queue( stop.m_iSquare, true );
		return;
	}

	if ( !pFrom || !IsSquare( pFrom->m_iSquare, pFrom->m_nSerial ) )
		return;
	for ( int iHop = m_Squares[pFrom->m_iSquare].m_iHopsOut; iHop >= 0; iHop = m_Hops[iHop].m_iNext )
	{
		DynaHop_t &hop = m_Hops[iHop];
		if ( hop.m_iTo == stop.m_iSquare && hop.m_nWay == stop.m_nWay )
			hop.m_nFailed = MIN( hop.m_nFailed + nTimes, 20 );
	}
}

bool CDynamesh::IsBadGround( const DynaStop_t &stop ) const
{
	return IsSquare( stop.m_iSquare, stop.m_nSerial ) && ( m_Squares[stop.m_iSquare].m_nFlags & ( DYNA_SF_HURT | DYNA_SF_DEADLY ) );
}

void CDynamesh::PraiseStop( const DynaStop_t &stop )
{
	m_nMade[stop.m_nWay]++;
	if ( IsSquare( stop.m_iSquare, stop.m_nSerial ) && m_Squares[stop.m_iSquare].m_nTrouble )
		m_Squares[stop.m_iSquare].m_nTrouble--;

	if ( stop.m_iHop >= 0 && stop.m_iHop < m_Hops.Top() )
	{
		DynaHop_t &hop = m_Hops[stop.m_iHop];
		if ( hop.m_bAlive && hop.m_iTo == stop.m_iSquare && hop.m_nWay == stop.m_nWay && hop.m_nFailed )
			hop.m_nFailed--;
	}
}
