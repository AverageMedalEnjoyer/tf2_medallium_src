// Groups the squares into bigger rectangles, for picking places to go.

#include "cbase.h"
#include "dynamesh/dynamesh_internal.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static const int kMostAcross = 10;
static const float kOffPlane = 6.0f;

void CDynameshAreas::Clear( void )
{
	m_Areas.RemoveAll();
	m_Links.RemoveAll();
	m_Marks.Purge();
	m_Todo.Purge();
	m_nPhase = DONE;
	m_iNext = 0;
}

void CDynameshAreas::Start( const CUtlVector< Vector > &starts )
{
	m_Areas.RemoveAll();
	m_Links.RemoveAll();
	m_Todo.RemoveAll();
	m_Marks.SetCount( g_Dynamesh.m_Squares.Top() );
	FOR_EACH_VEC( m_Marks, i )
	{
		m_Marks[i].m_iArea = UNREACHED;
		m_Marks[i].m_nSerial = 0;
	}

	m_nPhase = FLOOD;
	m_iNext = 0;
	FOR_EACH_VEC( starts, i )
		Reach( g_Dynamesh.NearestSquare( starts[i], 96.0f ) );
}

void CDynameshAreas::Reach( int iSquare )
{
	if ( !m_Marks.IsValidIndex( iSquare ) || m_Marks[iSquare].m_iArea != UNREACHED )
		return;

	const DynaSquare_t &square = g_Dynamesh.m_Squares[iSquare];
	if ( square.m_nFlags & DYNA_SF_DEADLY )
		return;

	m_Marks[iSquare].m_iArea = NO_AREA;
	m_Marks[iSquare].m_nSerial = square.m_nSerial;
	m_Todo.AddToTail( iSquare );
}

bool CDynameshAreas::IsMarked( int iSquare ) const
{
	return m_Marks.IsValidIndex( iSquare ) && m_Marks[iSquare].m_iArea != UNREACHED && g_Dynamesh.IsSquare( iSquare, m_Marks[iSquare].m_nSerial );
}

int CDynameshAreas::AreaOf( int iSquare, unsigned short nSerial ) const
{
	return ( m_nPhase == DONE && m_Marks.IsValidIndex( iSquare ) && m_Marks[iSquare].m_nSerial == nSerial ) ? MAX( m_Marks[iSquare].m_iArea, -1 ) : -1;
}

int CDynameshAreas::AreaAt( const Vector &vecPos, float flMaxDistance ) const
{
	const int iSquare = g_Dynamesh.NearestSquare( vecPos, flMaxDistance );
	return ( iSquare >= 0 ) ? AreaOf( iSquare, g_Dynamesh.m_Squares[iSquare].m_nSerial ) : -1;
}

bool CDynameshAreas::Work( double flUntil )
{
	for ( int nDone = 1; m_nPhase != DONE; nDone++ )
	{
		if ( ( nDone & 31 ) == 0 && Plat_FloatTime() > flUntil )
			return false;

		if ( m_iNext >= ( ( m_nPhase == FLOOD ) ? m_Todo.Count() : m_Marks.Count() ) )
		{
			m_iNext = 0;
			m_nPhase++;
			continue;
		}

		// always in the same order, so unchanged spots get the same rectangles
		const int iSquare = ( m_nPhase == FLOOD ) ? m_Todo[m_iNext] : m_iNext;
		m_iNext++;
		if ( !IsMarked( iSquare ) )
			continue;

		if ( m_nPhase == FLOOD )
		{
			const DynaSquare_t &square = g_Dynamesh.m_Squares[iSquare];
			m_Marks[iSquare].m_nKind = ( square.m_nFlags & ( DYNA_SF_CROUCH | DYNA_SF_HURT ) ) | ( square.Swims() ? DYNA_SF_WATER : 0 ) | ( g_Dynamesh.Host()->KindOf( square.Pos() ) << 8 );
			for ( int iSide = 0; iSide < DYNA_SIDES; iSide++ )
				Reach( square.m_iSide[iSide] );
			for ( int iHop = square.m_iHopsOut; iHop >= 0; iHop = g_Dynamesh.m_Hops[iHop].m_iNext )
				Reach( g_Dynamesh.m_Hops[iHop].m_iTo );
		}
		else if ( m_nPhase == GROUP )
		{
			if ( m_Marks[iSquare].m_iArea == NO_AREA )
				Group( iSquare );
		}
		else
		{
			AddLinks( iSquare );
		}
	}
	return true;
}

void CDynameshAreas::Group( int iSeed )
{
	const CDynaPool< DynaSquare_t, 10 > &squares = g_Dynamesh.m_Squares;
	const int nMiddle = kMostAcross, nKind = m_Marks[iSeed].m_nKind;
	static int s_iInside[2 * kMostAcross + 1][2 * kMostAcross + 1];

	const int iArea = m_Areas.AddToTail();
	m_Marks[iSeed].m_iArea = iArea;
	s_iInside[nMiddle][nMiddle] = iSeed;

	// min x, min y, max x, max y
	int nBox[4] = { nMiddle, nMiddle, nMiddle, nMiddle };
	float flSlope[2] = { 0.0f, 0.0f };
	bool bStuck[DYNA_SIDES] = { false, false, false, false };
	for ( int nGo = 0; !( bStuck[0] && bStuck[1] && bStuck[2] && bStuck[3] ); nGo++ )
	{
		const int iSide = nGo & 3;
		if ( bStuck[iSide] )
			continue;

		const int nAxis = g_DynaSideX[iSide] ? 0 : 1, nOther = 1 - nAxis;
		const int nWay = g_DynaSideX[iSide] + g_DynaSideY[iSide];
		const int nEdge = ( nWay > 0 ) ? nBox[nAxis + 2] : nBox[nAxis];
		bStuck[iSide] = true;
		if ( nBox[nAxis + 2] - nBox[nAxis] + 1 >= kMostAcross )
			continue;

		int iNew[kMostAcross];
		float flRise = 0.0f;
		bool bFits = true;
		const int nLong = nBox[nOther + 2] - nBox[nOther] + 1;
		for ( int i = 0; i < nLong && bFits; i++ )
		{
			const int nAt = nBox[nOther] + i;
			const int iFrom = nAxis ? s_iInside[nAt][nEdge] : s_iInside[nEdge][nAt];
			const int iThere = squares[iFrom].m_iSide[iSide];
			bFits = IsMarked( iThere ) && m_Marks[iThere].m_iArea == NO_AREA && m_Marks[iThere].m_nKind == nKind && squares[iThere].m_iSide[Dyna_Opposite( iSide )] == iFrom &&
				squares[iThere].m_nX == squares[iFrom].m_nX + g_DynaSideX[iSide] && squares[iThere].m_nY == squares[iFrom].m_nY + g_DynaSideY[iSide] &&
				( i == 0 || squares[iNew[i - 1]].m_iSide[nAxis ? 0 : 1] == iThere );
			iNew[i] = iThere;
			if ( bFits )
				flRise += ( squares[iThere].m_flZ - squares[iFrom].m_flZ ) * nWay / nLong;
		}
		if ( !bFits )
			continue;

		const bool bFirst = ( nBox[nAxis] == nBox[nAxis + 2] );
		const float flTilt = bFirst ? flRise : flSlope[nAxis];
		for ( int i = 0; i < nLong && bFits; i++ )
		{
			const float flZ = squares[iSeed].m_flZ + flTilt * ( nEdge + nWay - nMiddle ) + flSlope[nOther] * ( nBox[nOther] + i - nMiddle );
			bFits = fabsf( squares[iNew[i]].m_flZ - flZ ) < kOffPlane;
		}
		if ( !bFits )
			continue;

		flSlope[nAxis] = flTilt;
		for ( int i = 0; i < nLong; i++ )
		{
			m_Marks[iNew[i]].m_iArea = iArea;
			( nAxis ? s_iInside[nBox[nOther] + i][nEdge + nWay] : s_iInside[nEdge + nWay][nBox[nOther] + i] ) = iNew[i];
		}
		nBox[( nWay > 0 ) ? nAxis + 2 : nAxis] = nEdge + nWay;
		bStuck[iSide] = false;
	}

	const DynaSquare_t &seed = squares[iSeed];
	DynaArea_t &area = m_Areas[iArea];
	area.m_nKind = nKind >> 8;
	area.m_iFirstLink = -1;
	area.m_bCrouch = ( nKind & DYNA_SF_CROUCH ) != 0;
	area.m_bHurt = ( nKind & DYNA_SF_HURT ) != 0;
	area.m_bSwims = ( nKind & DYNA_SF_WATER ) != 0;
	for ( int i = 0; i < 4; i++ )
	{
		const float flX = ( ( i & 1 ) ? nBox[2] + 0.5f : nBox[0] - 0.5f ) - nMiddle;
		const float flY = ( ( i & 2 ) ? nBox[3] + 0.5f : nBox[1] - 0.5f ) - nMiddle;
		area.m_vecCorner[i].Init( CDynamesh::MiddleOf( seed.m_nX ) + flX * DYNAMESH_SQUARE_SIZE, CDynamesh::MiddleOf( seed.m_nY ) + flY * DYNAMESH_SQUARE_SIZE, seed.m_flZ + flX * flSlope[0] + flY * flSlope[1] );
	}
}

void CDynameshAreas::AddLinks( int iSquare )
{
	const DynaSquare_t &square = g_Dynamesh.m_Squares[iSquare];
	const int iFrom = m_Marks[iSquare].m_iArea;
	for ( int iSide = 0; iSide < DYNA_SIDES; iSide++ )
	{
		const int iThere = square.m_iSide[iSide];
		if ( IsMarked( iThere ) )
			AddLink( iFrom, m_Marks[iThere].m_iArea, 0.0f );
	}
	for ( int iHop = square.m_iHopsOut; iHop >= 0; iHop = g_Dynamesh.m_Hops[iHop].m_iNext )
	{
		const DynaHop_t &hop = g_Dynamesh.m_Hops[iHop];
		if ( IsMarked( hop.m_iTo ) && hop.m_nWay != DYNA_WIND && g_Dynamesh.CanTake( hop, NULL ) )
			AddLink( iFrom, m_Marks[hop.m_iTo].m_iArea, hop.m_vecLand.z - hop.m_vecTakeOff.z );
	}
}

void CDynameshAreas::AddLink( int iFrom, int iTo, float flUp )
{
	if ( iFrom < 0 || iTo < 0 || iFrom == iTo )
		return;

	for ( int i = m_Areas[iFrom].m_iFirstLink; i >= 0; i = m_Links[i].m_iNext )
	{
		if ( m_Links[i].m_iTo == iTo )
		{
			if ( fabsf( flUp ) < fabsf( m_Links[i].m_flUp ) )
				m_Links[i].m_flUp = flUp;
			return;
		}
	}

	const int iLink = m_Links.AddToTail();
	m_Links[iLink].m_iTo = iTo;
	m_Links[iLink].m_flUp = flUp;
	m_Links[iLink].m_iNext = m_Areas[iFrom].m_iFirstLink;
	m_Areas[iFrom].m_iFirstLink = iLink;
}
