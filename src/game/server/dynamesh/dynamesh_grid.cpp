// Squares and links.

#include "cbase.h"
#include "dynamesh/dynamesh_internal.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

// E N W S
const int g_DynaSideX[DYNA_SIDES] = { 1, 0, -1, 0 };
const int g_DynaSideY[DYNA_SIDES] = { 0, 1, 0, -1 };

// safety limit
static const int kMaxSquares = 200000;

bool CDynamesh::IsSquare( int i, unsigned short nSerial ) const
{
	return i >= 0 && i < m_Squares.Top() && m_Squares[i].IsAlive() && m_Squares[i].m_nSerial == nSerial;
}

int CDynamesh::FindInColumn( int nX, int nY, float flZ, float flWithin )
{
	int iBest = -1;
	for ( int i = FirstInColumn( nX, nY ); i >= 0; i = m_Squares[i].m_iNext )
	{
		const float flApart = fabsf( m_Squares[i].m_flZ - flZ );
		if ( flApart <= flWithin && !( m_Squares[i].m_nLow & DYNA_LOW_PERCH ) )
		{
			flWithin = flApart;
			iBest = i;
		}
	}
	return iBest;
}

// height of the closest square below, or its own height if there's none
float CDynamesh::GroundUnder( const Vector &vecPoint )
{
	const int nX = ColumnOf( vecPoint.x );
	const int nY = ColumnOf( vecPoint.y );
	for ( int nReach = 0; nReach <= 1; nReach++ )
	{
		float flBest = -FLT_MAX;
		for ( int y = nY - nReach; y <= nY + nReach; y++ )
		{
			for ( int x = nX - nReach; x <= nX + nReach; x++ )
			{
				for ( int i = FirstInColumn( x, y ); i >= 0; i = m_Squares[i].m_iNext )
				{
					if ( m_Squares[i].m_flZ <= vecPoint.z + 8.0f )
						flBest = MAX( flBest, m_Squares[i].m_flZ );
				}
			}
		}
		if ( flBest > -FLT_MAX )
			return MIN( flBest, vecPoint.z );
	}
	return vecPoint.z;
}

int CDynamesh::NearestSquare( const Vector &vecPoint, float flMaxDistance, float flUp, float flDown )
{
	if ( !m_bActive )
		return -1;

	const int nX = ColumnOf( vecPoint.x );
	const int nY = ColumnOf( vecPoint.y );
	const int nRings = (int)( flMaxDistance / DYNAMESH_SQUARE_SIZE ) + 1;

	int iBest = -1;
	float flBest = ::Square( flMaxDistance + DYNAMESH_SQUARE_SIZE * 0.5f );
	for ( int nRing = 0; nRing <= nRings; nRing++ )
	{
		// can't get closer than this ring
		if ( iBest >= 0 && flBest < ::Square( ( nRing - 1 ) * DYNAMESH_SQUARE_SIZE ) )
			break;

		for ( int y = nY - nRing; y <= nY + nRing; y++ )
		{
			const bool bEdge = ( y == nY - nRing || y == nY + nRing );
			for ( int x = nX - nRing; x <= nX + nRing; x += ( bEdge || !nRing ) ? 1 : 2 * nRing )
			{
				for ( int i = FirstInColumn( x, y ); i >= 0; i = m_Squares[i].m_iNext )
				{
					const DynaSquare_t &square = m_Squares[i];
					const float flHigher = square.m_flZ - vecPoint.z;
					if ( flHigher > flUp || flHigher < -flDown || ( square.m_nLow & DYNA_LOW_PERCH ) )
						continue;

					// height counts more
					const float flDistance = ::Square( square.X() - vecPoint.x ) + ::Square( square.Y() - vecPoint.y ) + ::Square( flHigher * 1.5f );
					if ( flDistance < flBest )
					{
						flBest = flDistance;
						iBest = i;
					}
				}
			}
		}
	}

	// sunk below it
	Vector vecUp = vecPoint;
	if ( iBest < 0 && FloatsAt( vecPoint, vecUp.z ) && fabsf( vecUp.z - vecPoint.z ) > 2.0f )
		return NearestSquare( vecUp, flMaxDistance, flUp, flDown );
	return iBest;
}

// tell the view to redraw it
void CDynamesh::Touched( const DynaSquare_t &square )
{
	m_nShapeStamp++;
	// shared corners, could be the next block
	const int nX0 = MAX( 0, square.m_nX - 1 ) / DYNA_BLOCK_SIDE, nX1 = MIN( DYNA_GRID_SIDE - 1, square.m_nX + 1 ) / DYNA_BLOCK_SIDE;
	const int nY0 = MAX( 0, square.m_nY - 1 ) / DYNA_BLOCK_SIDE, nY1 = MIN( DYNA_GRID_SIDE - 1, square.m_nY + 1 ) / DYNA_BLOCK_SIDE;
	for ( int nY = nY0; nY <= nY1; nY++ )
	{
		for ( int nX = nX0; nX <= nX1; nX++ )
		{
			DynaBlock_t *pBlock = m_pBlocks[nY * DYNA_BLOCKS_SIDE + nX];
			if ( pBlock )
				pBlock->m_nStamp++;
		}
	}
}

// at the feet
int CDynamesh::NewSquare( const Vector &vecPos, const DynaFloor_t &floor, bool bCrouch )
{
	const int nX = ColumnOf( vecPos.x );
	const int nY = ColumnOf( vecPos.y );
	if ( !InGrid( nX, nY ) || m_Squares.Count() >= kMaxSquares )
		return -1;

	const int iBlock = ( nY / DYNA_BLOCK_SIDE ) * DYNA_BLOCKS_SIDE + nX / DYNA_BLOCK_SIDE;
	DynaBlock_t *pBlock = m_pBlocks[iBlock];
	if ( !pBlock )
	{
		pBlock = new DynaBlock_t;
		memset( pBlock, 0, sizeof( *pBlock ) );
		memset( pBlock->m_iFirst, -1, sizeof( pBlock->m_iFirst ) );
		pBlock->m_nX = nX / DYNA_BLOCK_SIDE;
		pBlock->m_nY = nY / DYNA_BLOCK_SIDE;
		m_pBlocks[iBlock] = pBlock;
		m_UsedBlocks.AddToTail( iBlock );
	}

	// no crouching under water
	if ( bCrouch && ( enginetrace->GetPointContents( vecPos + Vector( 0, 0, m_Mover.m_flDuckHeight * 0.7f ) ) & MASK_WATER ) )
		return -1;

	const int i = m_Squares.Take();
	if ( i < 0 )
		return -1;

	DynaSquare_t &square = m_Squares[i];
	square.m_nX = nX;
	square.m_nY = nY;
	square.m_nOffX = (signed char)RoundFloatToInt( ( vecPos.x - MiddleOf( nX ) ) * 4.0f );
	square.m_nOffY = (signed char)RoundFloatToInt( ( vecPos.y - MiddleOf( nY ) ) * 4.0f );
	square.m_flZ = vecPos.z;
	square.m_nNormalX = (signed char)( floor.m_vecNormal.x * 100.0f );
	square.m_nNormalY = (signed char)( floor.m_vecNormal.y * 100.0f );
	square.m_nFlags = DYNA_SF_ALIVE | ( bCrouch ? DYNA_SF_CROUCH : 0 );
	square.m_iHopsOut = square.m_iHopsIn = -1;
	square.m_nLow = SwimsAt( vecPos ) ? ( DYNA_LOW_SWIMS | DYNA_LOW_WET ) : ( enginetrace->GetPointContents( vecPos + Vector( 0, 0, 2 ) ) & MASK_WATER ) ? DYNA_LOW_WET : 0;
	for ( int iSide = 0; iSide < DYNA_SIDES; iSide++ )
		square.m_iSide[iSide] = -1;

	square.m_nFlags |= HurtAt( vecPos ) | BlownAt( vecPos );
	if ( enginetrace->GetPointContents( vecPos + Vector( 0, 0, m_Mover.m_flHeight * 0.9f ) ) & MASK_WATER )
		square.m_nFlags |= DYNA_SF_WATER;

	int &iFirst = pBlock->m_iFirst[ ( nY % DYNA_BLOCK_SIDE ) * DYNA_BLOCK_SIDE + nX % DYNA_BLOCK_SIDE ];
	square.m_iNext = iFirst;
	iFirst = i;
	pBlock->m_nSquares++;
	Touched( square );
	return i;
}

void CDynamesh::RemoveSquare( int iSquare )
{
	DynaSquare_t &square = m_Squares[iSquare];
	if ( !square.IsAlive() )
		return;

	for ( int iSide = 0; iSide < DYNA_SIDES; iSide++ )
	{
		Part( iSquare, iSide );

		// neighbours can link here one way
		for ( int i = FirstInColumn( square.m_nX + g_DynaSideX[iSide], square.m_nY + g_DynaSideY[iSide] ); i >= 0; i = m_Squares[i].m_iNext )
		{
			if ( m_Squares[i].m_iSide[Dyna_Opposite( iSide )] == iSquare )
				m_Squares[i].m_iSide[Dyna_Opposite( iSide )] = -1;
		}
	}
	while ( square.m_iHopsOut >= 0 )
		RemoveHop( square.m_iHopsOut );
	while ( square.m_iHopsIn >= 0 )
		RemoveHop( square.m_iHopsIn );

	DynaBlock_t *pBlock = BlockAt( square.m_nX, square.m_nY );
	int *pLink = &pBlock->m_iFirst[ ( square.m_nY % DYNA_BLOCK_SIDE ) * DYNA_BLOCK_SIDE + square.m_nX % DYNA_BLOCK_SIDE ];
	while ( *pLink >= 0 && *pLink != iSquare )
		pLink = &m_Squares[*pLink].m_iNext;
	if ( *pLink == iSquare )
		*pLink = square.m_iNext;
	pBlock->m_nSquares--;
	Touched( square );

	square.m_nFlags = 0;
	m_Squares.GiveBack( iSquare );
}

static void Dyna_SetLow( DynaSquare_t &square, int iSide, bool bLow )
{
	if ( bLow )
		square.m_nLow |= ( 1 << iSide );
	else
		square.m_nLow &= ~( 1 << iSide );
}

void CDynamesh::Join( int iFrom, int iTo, int iSide, bool bLow )
{
	DynaSquare_t &from = m_Squares[iFrom];
	DynaSquare_t &to = m_Squares[iTo];
	if ( from.m_iSide[iSide] != iTo )
	{
		from.m_iSide[iSide] = iTo;
		Touched( from );
	}
	if ( to.m_iSide[Dyna_Opposite( iSide )] < 0 )
	{
		to.m_iSide[Dyna_Opposite( iSide )] = iFrom;
		Touched( to );
	}
	Dyna_SetLow( from, iSide, bLow );
	if ( to.m_iSide[Dyna_Opposite( iSide )] == iFrom )
		Dyna_SetLow( to, Dyna_Opposite( iSide ), bLow );
}

void CDynamesh::Part( int iSquare, int iSide )
{
	const int iOther = m_Squares[iSquare].m_iSide[iSide];
	if ( iOther < 0 )
		return;

	m_Squares[iSquare].m_iSide[iSide] = -1;
	Touched( m_Squares[iSquare] );
	if ( m_Squares[iOther].m_iSide[Dyna_Opposite( iSide )] == iSquare )
	{
		m_Squares[iOther].m_iSide[Dyna_Opposite( iSide )] = -1;
		Touched( m_Squares[iOther] );
	}
}

int CDynamesh::NewHop( int iFrom, int iTo, DynaWay_t nWay, const Vector &vecTakeOff, const Vector &vecLand, float flOverZ )
{
	if ( iFrom < 0 || iTo < 0 || iFrom == iTo )
		return -1;

	for ( int i = m_Squares[iFrom].m_iHopsOut; i >= 0; i = m_Hops[i].m_iNext )
	{
		if ( m_Hops[i].m_iTo == iTo && m_Hops[i].m_nWay == nWay )
			return i;
	}

	// don't jump on things that are falling
	if ( nWay == DYNA_JUMP || nWay == DYNA_DUCKJUMP || nWay == DYNA_DROP )
	{
		trace_t tr;
		Sweep( vecLand + Vector( 0, 0, 4 ), vecLand - Vector( 0, 0, 8 ), m_Mover.m_flDuckHeight - 4.0f, tr );
		if ( tr.m_pEnt && !tr.m_pEnt->IsWorld() && !m_pHost->HoldsUp( tr.m_pEnt ) )
			return -1;
	}

	// past something deadly
	const float flHalf = m_Mover.m_flHalfWidth;
	Vector vecMins, vecMaxs;
	VectorMin( vecTakeOff, vecLand, vecMins );
	VectorMax( vecTakeOff, vecLand, vecMaxs );
	vecMins.z = MIN( vecMins.z, flOverZ );
	vecMaxs.z = MAX( vecMaxs.z, flOverZ );
	const int nHurt = HurtIn( vecMins - Vector( flHalf, flHalf, 0 ), vecMaxs + Vector( flHalf, flHalf, m_Mover.m_flHeight ) );
	if ( nHurt & DYNA_SF_DEADLY )
		return -1;

	const bool bGap = ( nWay == DYNA_JUMP || nWay == DYNA_DUCKJUMP ) && IsOverGap( vecTakeOff, vecLand, flOverZ );
	const int i = m_Hops.Take();
	if ( i < 0 )
		return -1;

	DynaHop_t &hop = m_Hops[i];
	hop.m_bAlive = true;
	hop.m_bHurt = ( nHurt != 0 );
	hop.m_bLoose = false;
	hop.m_bGap = bGap;
	hop.m_iFrom = iFrom;
	hop.m_iTo = iTo;
	hop.m_nWay = nWay;
	hop.m_vecTakeOff = vecTakeOff;
	hop.m_vecLand = vecLand;
	hop.m_flOverZ = flOverZ;
	hop.m_flNeeds = 0.0f;
	hop.m_nOwner = 0;
	hop.m_iNext = m_Squares[iFrom].m_iHopsOut;
	hop.m_iNextIn = m_Squares[iTo].m_iHopsIn;
	m_Squares[iFrom].m_iHopsOut = i;
	m_Squares[iTo].m_iHopsIn = i;
	m_nHopCount[nWay]++;
	Touched( m_Squares[iFrom] );
	return i;
}

void CDynamesh::RemoveHop( int iHop )
{
	DynaHop_t &hop = m_Hops[iHop];
	if ( !hop.m_bAlive )
		return;

	int *pLink = &m_Squares[hop.m_iFrom].m_iHopsOut;
	while ( *pLink >= 0 && *pLink != iHop )
		pLink = &m_Hops[*pLink].m_iNext;
	if ( *pLink == iHop )
		*pLink = hop.m_iNext;

	pLink = &m_Squares[hop.m_iTo].m_iHopsIn;
	while ( *pLink >= 0 && *pLink != iHop )
		pLink = &m_Hops[*pLink].m_iNextIn;
	if ( *pLink == iHop )
		*pLink = hop.m_iNextIn;

	Touched( m_Squares[hop.m_iFrom] );
	m_nHopCount[hop.m_nWay]--;
	hop.m_bAlive = false;
	m_Hops.GiveBack( iHop );
}

// -1 = none. Diagonals need both ways open. pLow: has to crouch.
int CDynamesh::StepOver( int iSquare, int nX, int nY, bool *pLow )
{
	if ( pLow )
		*pLow = false;
	const DynaSquare_t &square = m_Squares[iSquare];
	const int nAcross = nX - square.m_nX;
	const int nAlong = nY - square.m_nY;
	if ( !nAcross && !nAlong )
		return iSquare;
	if ( abs( nAcross ) > 1 || abs( nAlong ) > 1 )
		return -1;

	const int iSideX = nAcross ? ( nAcross > 0 ? 0 : 2 ) : -1;
	const int iSideY = nAlong ? ( nAlong > 0 ? 1 : 3 ) : -1;
	if ( iSideY < 0 || iSideX < 0 )
	{
		const int iSide = ( iSideY < 0 ) ? iSideX : iSideY;
		if ( pLow )
			*pLow = ( square.m_nLow & ( 1 << iSide ) ) != 0;
		return square.m_iSide[iSide];
	}

	const int iFirst = square.m_iSide[iSideX];
	const int iSecond = square.m_iSide[iSideY];
	if ( iFirst < 0 || iSecond < 0 )
		return -1;
	if ( pLow )
		*pLow = ( ( square.m_nLow | m_Squares[iFirst].m_nLow | m_Squares[iSecond].m_nLow ) & ( ( 1 << iSideX ) | ( 1 << iSideY ) ) ) != 0;
	const int iThere = m_Squares[iFirst].m_iSide[iSideY];
	return iThere == m_Squares[iSecond].m_iSide[iSideX] ? iThere : -1;
}

// iFrom -1 = from nowhere
bool CDynamesh::NeedsCrouch( int iFrom, int iTo )
{
	const DynaSquare_t &to = m_Squares[iTo];
	if ( to.m_nFlags & DYNA_SF_CROUCH )
		return true;
	bool bLow = false;
	return iFrom >= 0 && StepOver( iFrom, to.m_nX, to.m_nY, &bLow ) == iTo && bLow;
}

// A square is as wide as a player, so if every corner of the hull stays on linked squares nothing is in the way.
bool CDynamesh::CanWalkStraight( int iSquare, const Vector &vecFrom, const Vector &vecTo )
{
	Vector2D vecAlong( vecTo.x - vecFrom.x, vecTo.y - vecFrom.y );
	const float flLength = vecAlong.NormalizeInPlace();
	const float flSide = m_Mover.m_flHalfWidth - 1.0f;
	const float flCover = DYNAMESH_SQUARE_SIZE * 0.5f + 1.0f;

	// wind timing is up to the route
	const int nNotOver = DYNA_SF_CROUCH | DYNA_SF_HURT | ( ( m_Squares[iSquare].m_nFlags & DYNA_SF_BLOWN ) ? 0 : DYNA_SF_BLOWN );
	const int nSteps = MAX( 1, (int)ceilf( flLength / 12.0f ) );

	for ( int n = 0; n <= nSteps; n++ )
	{
		const float flAt = flLength * n / nSteps;
		const float flX = vecFrom.x + vecAlong.x * flAt;
		const float flY = vecFrom.y + vecAlong.y * flAt;

		bool bLow;
		const int iNext = StepOver( iSquare, ColumnOf( flX ), ColumnOf( flY ), &bLow );
		if ( iNext < 0 || bLow )
			return false;
		iSquare = iNext;

		if ( m_Squares[iSquare].m_nFlags & nNotOver )
			return false;

		if ( flAt < 8.0f || flLength - flAt < 8.0f )
			continue;
		for ( int iCorner = 0; iCorner < 4; iCorner++ )
		{
			const float flCornerX = flX + ( ( iCorner & 1 ) ? flSide : -flSide );
			const float flCornerY = flY + ( ( iCorner & 2 ) ? flSide : -flSide );
			const int iCovers = StepOver( iSquare, ColumnOf( flCornerX ), ColumnOf( flCornerY ), &bLow );
			if ( iCovers < 0 || bLow )
				return false;

			const DynaSquare_t &covers = m_Squares[iCovers];
			if ( fabsf( covers.X() - flCornerX ) > flCover || fabsf( covers.Y() - flCornerY ) > flCover )
				return false;
			if ( covers.m_nFlags & nNotOver )
				return false;
		}
	}

	// right floor?
	return fabsf( m_Squares[iSquare].m_flZ - vecTo.z ) < 40.0f;
}

void CDynamesh::PurgeGrid( void )
{
	for ( int i = 0; i < m_UsedBlocks.Count(); i++ )
	{
		delete m_pBlocks[m_UsedBlocks[i]];
		m_pBlocks[m_UsedBlocks[i]] = NULL;
	}
	m_UsedBlocks.Purge();
	m_Squares.Purge();
	m_Hops.Purge();
	memset( m_nHopCount, 0, sizeof( m_nHopCount ) );
}
