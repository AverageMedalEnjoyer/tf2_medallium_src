// Groups the squares into bigger rectangles, for code that thinks in nav areas.

#include "cbase.h"
#include "dynamesh/dynamesh_internal.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static const int kMostAcross = 10;
static const float kOffPlane = 6.0f;

static int Dyna_SideTowards( const Vector &vecTo )
{
	if ( fabsf( vecTo.x ) > fabsf( vecTo.y ) )
		return ( vecTo.x > 0.0f ) ? 0 : 2;
	return ( vecTo.y > 0.0f ) ? 1 : 3;
}

void Dynamesh_ListAreas( const CUtlVector< Vector > &starts, CUtlVector< DynaArea_t > &areas, CUtlVector< DynaAreaLink_t > &links )
{
	areas.RemoveAll();
	links.RemoveAll();
	g_Dynamesh.ListAreas( starts, areas, links );
}

void CDynamesh::ListAreas( const CUtlVector< Vector > &starts, CUtlVector< DynaArea_t > &areas, CUtlVector< DynaAreaLink_t > &links )
{
	const int nTop = m_Squares.Top();
	enum { UNREACHED = -2, NO_AREA = -1 };
	CUtlVector< int > areaOf, todo, kinds;
	areaOf.SetCount( nTop );
	kinds.SetCount( nTop );
	for ( int i = 0; i < nTop; i++ )
		areaOf[i] = UNREACHED;

	FOR_EACH_VEC( starts, i )
	{
		const int iSquare = NearestSquare( starts[i], 96.0f );
		if ( iSquare >= 0 && areaOf[iSquare] == UNREACHED )
		{
			areaOf[iSquare] = NO_AREA;
			todo.AddToTail( iSquare );
		}
	}
	for ( int iNext = 0; iNext < todo.Count(); iNext++ )
	{
		const DynaSquare_t &square = m_Squares[todo[iNext]];
		for ( int iSide = 0; iSide < DYNA_SIDES; iSide++ )
		{
			const int iThere = square.m_iSide[iSide];
			if ( iThere >= 0 && areaOf[iThere] == UNREACHED && !( m_Squares[iThere].m_nFlags & DYNA_SF_DEADLY ) )
			{
				areaOf[iThere] = NO_AREA;
				todo.AddToTail( iThere );
			}
		}
		for ( int iHop = square.m_iHopsOut; iHop >= 0; iHop = m_Hops[iHop].m_iNext )
		{
			const int iThere = m_Hops[iHop].m_iTo;
			if ( areaOf[iThere] == UNREACHED && !( m_Squares[iThere].m_nFlags & DYNA_SF_DEADLY ) )
			{
				areaOf[iThere] = NO_AREA;
				todo.AddToTail( iThere );
			}
		}
	}

	FOR_EACH_VEC( todo, i )
	{
		const DynaSquare_t &square = m_Squares[todo[i]];
		kinds[todo[i]] = ( square.m_nFlags & ( DYNA_SF_CROUCH | DYNA_SF_HURT ) ) | ( square.Swims() ? DYNA_SF_WATER : 0 ) | ( m_pHost->KindOf( square.Pos() ) << 8 );
	}

	const int nMiddle = kMostAcross;
	static int s_iInside[2 * kMostAcross + 1][2 * kMostAcross + 1];
	FOR_EACH_VEC( todo, iFirst )
	{
		const int iSeed = todo[iFirst];
		if ( areaOf[iSeed] != NO_AREA )
			continue;

		const int iArea = areas.AddToTail();
		areaOf[iSeed] = iArea;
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
				const int iThere = m_Squares[iFrom].m_iSide[iSide];
				bFits = iThere >= 0 && areaOf[iThere] == NO_AREA && kinds[iThere] == kinds[iSeed] && m_Squares[iThere].m_iSide[Dyna_Opposite( iSide )] == iFrom &&
					m_Squares[iThere].m_nX == m_Squares[iFrom].m_nX + g_DynaSideX[iSide] && m_Squares[iThere].m_nY == m_Squares[iFrom].m_nY + g_DynaSideY[iSide] &&
					( i == 0 || m_Squares[iNew[i - 1]].m_iSide[nAxis ? 0 : 1] == iThere );
				iNew[i] = iThere;
				if ( bFits )
					flRise += ( m_Squares[iThere].m_flZ - m_Squares[iFrom].m_flZ ) * nWay / nLong;
			}
			if ( !bFits )
				continue;

			const bool bFirst = ( nBox[nAxis] == nBox[nAxis + 2] );
			const float flTilt = bFirst ? flRise : flSlope[nAxis];
			for ( int i = 0; i < nLong && bFits; i++ )
			{
				const float flZ = m_Squares[iSeed].m_flZ + flTilt * ( nEdge + nWay - nMiddle ) + flSlope[nOther] * ( nBox[nOther] + i - nMiddle );
				bFits = fabsf( m_Squares[iNew[i]].m_flZ - flZ ) < kOffPlane;
			}
			if ( !bFits )
				continue;

			flSlope[nAxis] = flTilt;
			for ( int i = 0; i < nLong; i++ )
			{
				areaOf[iNew[i]] = iArea;
				( nAxis ? s_iInside[nBox[nOther] + i][nEdge + nWay] : s_iInside[nEdge + nWay][nBox[nOther] + i] ) = iNew[i];
			}
			nBox[( nWay > 0 ) ? nAxis + 2 : nAxis] = nEdge + nWay;
			bStuck[iSide] = false;
		}

		const DynaSquare_t &seed = m_Squares[iSeed];
		DynaArea_t &area = areas[iArea];
		area.m_bCrouch = ( kinds[iSeed] & DYNA_SF_CROUCH ) != 0;
		area.m_bHurt = ( kinds[iSeed] & DYNA_SF_HURT ) != 0;
		area.m_bSwims = ( kinds[iSeed] & DYNA_SF_WATER ) != 0;
		for ( int i = 0; i < 4; i++ )
		{
			const float flX = ( ( i & 1 ) ? nBox[2] + 0.5f : nBox[0] - 0.5f ) - nMiddle;
			const float flY = ( ( i & 2 ) ? nBox[3] + 0.5f : nBox[1] - 0.5f ) - nMiddle;
			area.m_vecCorner[i].Init( MiddleOf( seed.m_nX ) + flX * DYNAMESH_SQUARE_SIZE, MiddleOf( seed.m_nY ) + flY * DYNAMESH_SQUARE_SIZE, seed.m_flZ + flX * flSlope[0] + flY * flSlope[1] );
		}
	}

	FOR_EACH_VEC( todo, i )
	{
		const DynaSquare_t &square = m_Squares[todo[i]];
		DynaAreaLink_t link;
		link.m_iFrom = areaOf[todo[i]];
		for ( int iSide = 0; iSide < DYNA_SIDES; iSide++ )
		{
			link.m_iTo = ( square.m_iSide[iSide] >= 0 ) ? areaOf[square.m_iSide[iSide]] : -1;
			link.m_iSide = iSide;
			if ( link.m_iTo >= 0 && link.m_iTo != link.m_iFrom )
				links.AddToTail( link );
		}
		for ( int iHop = square.m_iHopsOut; iHop >= 0; iHop = m_Hops[iHop].m_iNext )
		{
			const DynaHop_t &hop = m_Hops[iHop];
			if ( hop.m_nWay == DYNA_LADDER || hop.m_nWay == DYNA_WIND || !CanTake( hop, NULL ) )
				continue;
			link.m_iTo = areaOf[hop.m_iTo];
			link.m_iSide = Dyna_SideTowards( m_Squares[hop.m_iTo].Pos() - square.Pos() );
			if ( link.m_iTo >= 0 && link.m_iTo != link.m_iFrom )
				links.AddToTail( link );
		}
	}
}
