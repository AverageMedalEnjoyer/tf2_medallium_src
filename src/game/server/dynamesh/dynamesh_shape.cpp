// Square outlines for the view. Inner corners snap to the grid, outer ones stretch to the wall or ledge.
// Only calculated when someone's looking.

#include "cbase.h"
#include "dynamesh/dynamesh_internal.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

// two squares meet halfway in an empty column
static const float kStretch = DYNAMESH_SQUARE_SIZE * 0.5f;

float CDynamesh::GroundAt( const DynaSquare_t &square, float flX, float flY ) const
{
	if ( !square.m_nNormalX && !square.m_nNormalY )
		return square.m_flZ;

	// hull rests on the high side
	const float flNormalX = square.m_nNormalX * 0.01f, flNormalY = square.m_nNormalY * 0.01f;
	const float flUp = sqrtf( MAX( 0.1f, 1.0f - flNormalX * flNormalX - flNormalY * flNormalY ) );
	const float flTiltX = -flNormalX / flUp, flTiltY = -flNormalY / flUp;
	const float flSink = m_Mover.m_flHalfWidth * ( fabsf( flTiltX ) + fabsf( flTiltY ) );
	return square.m_flZ - flSink + flTiltX * ( flX - square.X() ) + flTiltY * ( flY - square.Y() );
}

struct DynaCorner_t
{
	int			m_iAround[2][2];
	int			m_nAround;
	Vector		m_vecGrid;
	Vector2D	m_vecOut;
	float		m_flHighest;
	bool		m_bStairs;
	bool		m_bCrouch;
	bool		m_bSwims;
};

float CDynamesh::CornerGround( const DynaCorner_t &corner, float flX, float flY ) const
{
	float flSum = 0.0f;
	for ( int i = 0; i < 4; i++ )
	{
		const int iSquare = corner.m_iAround[i & 1][i >> 1];
		if ( iSquare >= 0 )
			flSum += GroundAt( m_Squares[iSquare], flX, flY );
	}
	return flSum / corner.m_nAround;
}

bool CDynamesh::CornerDown( const DynaCorner_t &corner, Vector &vecPoint ) const
{
	const float flGround = CornerGround( corner, vecPoint.x, vecPoint.y );
	if ( corner.m_bSwims )
	{
		vecPoint.z = flGround;
		return true;
	}
	const float flReach = m_Mover.m_flStep + 1.0f;
	const Vector vecTop( vecPoint.x, vecPoint.y, flGround + flReach );
	const Vector vecBottom( vecPoint.x, vecPoint.y, flGround - flReach );

	// on top of the steps
	const float flWide = corner.m_bStairs ? 8.0f : 0.0f;
	CDynaFilter filter;
	trace_t tr;
	Ray_t ray;
	ray.Init( vecTop, vecBottom, Vector( -flWide, -flWide, 0 ), Vector( flWide, flWide, 0 ) );
	enginetrace->TraceRay( ray, MASK_PLAYERSOLID, &filter, &tr );
	if ( tr.startsolid && flWide > 0.0f )
	{
		ray.Init( vecTop, vecBottom );
		enginetrace->TraceRay( ray, MASK_PLAYERSOLID, &filter, &tr );
	}
	vecPoint.z = ( tr.startsolid || tr.fraction >= 1.0f ) ? flGround : tr.endpos.z;
	return tr.startsolid || tr.fraction < 1.0f;
}

Vector CDynamesh::CornerOut( const DynaCorner_t &corner, const Vector2D &vecFrom, const Vector2D &vecTo ) const
{
	const float flLow = corner.m_flHighest + m_Mover.m_flStep;
	const float flTall = ( corner.m_bCrouch ? m_Mover.m_flDuckHeight : m_Mover.m_flHeight ) - m_Mover.m_flStep;
	CDynaFilter filter;
	trace_t tr;
	Ray_t ray;
	ray.Init( Vector( vecFrom.x, vecFrom.y, flLow ), Vector( vecTo.x, vecTo.y, flLow ), Vector( -0.25f, -0.25f, 0 ), Vector( 0.25f, 0.25f, flTall ) );
	enginetrace->TraceRay( ray, MASK_PLAYERSOLID, &filter, &tr );

	Vector vecAt( vecFrom.x, vecFrom.y, 0 );
	if ( !tr.startsolid )
		vecAt = tr.endpos;
	if ( CornerDown( corner, vecAt ) )
		return vecAt;

	// binary search for the edge
	Vector2D vecGood = vecFrom, vecBad = vecAt.AsVector2D();
	for ( int i = 0; i < 5; i++ )
	{
		Vector vecMiddle( ( vecGood.x + vecBad.x ) * 0.5f, ( vecGood.y + vecBad.y ) * 0.5f, 0 );
		if ( CornerDown( corner, vecMiddle ) )
			vecGood = vecMiddle.AsVector2D();
		else
			vecBad = vecMiddle.AsVector2D();
	}
	vecAt.Init( vecGood.x, vecGood.y, 0 );
	CornerDown( corner, vecAt );
	return vecAt;
}

// same result for every square that shares it
Vector CDynamesh::ShapeCorner( int iSquare, int nSignX, int nSignY )
{
	const DynaSquare_t &square = m_Squares[iSquare];
	const int iSideX = nSignX > 0 ? 0 : 2;
	const int iSideY = nSignY > 0 ? 1 : 3;

	DynaCorner_t corner;
	int &iBeside = corner.m_iAround[1][0];
	int &iBefore = corner.m_iAround[0][1];
	int &iAcross = corner.m_iAround[1][1];
	corner.m_iAround[0][0] = iSquare;
	iBeside = square.m_iSide[iSideX];
	iBefore = square.m_iSide[iSideY];
	iAcross = ( iBeside >= 0 ) ? m_Squares[iBeside].m_iSide[iSideY] : -1;
	if ( iAcross < 0 && iBefore >= 0 )
		iAcross = m_Squares[iBefore].m_iSide[iSideX];
	if ( iBefore < 0 && iAcross >= 0 )
		iBefore = m_Squares[iAcross].m_iSide[Dyna_Opposite( iSideX )];
	if ( iBeside < 0 && iAcross >= 0 )
		iBeside = m_Squares[iAcross].m_iSide[Dyna_Opposite( iSideY )];

	corner.m_vecGrid.Init( MiddleOf( square.m_nX ) + nSignX * kStretch, MiddleOf( square.m_nY ) + nSignY * kStretch, square.m_flZ );
	corner.m_vecOut.Init();
	corner.m_nAround = 0;
	corner.m_flHighest = -FLT_MAX;
	corner.m_bStairs = corner.m_bCrouch = corner.m_bSwims = false;
	bool bTaken = false;
	for ( int i = 0; i < 4; i++ )
	{
		const int nBeyondX = i & 1, nBeyondY = i >> 1;
		const int iThis = corner.m_iAround[nBeyondX][nBeyondY];
		if ( iThis < 0 )
		{
			// not linked
			const int nX = square.m_nX + nBeyondX * nSignX, nY = square.m_nY + nBeyondY * nSignY;
			bTaken = bTaken || FindInColumn( nX, nY, square.m_flZ, m_Mover.m_flStep ) >= 0;
			continue;
		}

		const DynaSquare_t &around = m_Squares[iThis];
		corner.m_nAround++;
		corner.m_flHighest = MAX( corner.m_flHighest, around.m_flZ );
		corner.m_bStairs = corner.m_bStairs || around.m_nGround == DYNA_STAIRS;
		corner.m_bCrouch = corner.m_bCrouch || ( around.m_nFlags & DYNA_SF_CROUCH );
		corner.m_bSwims = corner.m_bSwims || around.Swims();
		corner.m_vecOut += Vector2D( nBeyondX ? -nSignX : nSignX, nBeyondY ? -nSignY : nSignY );
	}

	if ( corner.m_nAround == 4 )
	{
		CornerDown( corner, corner.m_vecGrid );
		return corner.m_vecGrid;
	}

	const Vector2D vecGrid = corner.m_vecGrid.AsVector2D();
	const float flStretch = bTaken ? 0.0f : kStretch;
	if ( corner.m_nAround == 1 )
	{
		// sideways first, then ahead, to get into corners
		const Vector2D vecFrom( square.X(), square.Y() );
		const Vector vecAside = CornerOut( corner, vecFrom, Vector2D( vecGrid.x + nSignX * flStretch, vecFrom.y ) );
		return CornerOut( corner, Vector2D( vecAside.x - nSignX * 0.5f, vecFrom.y ), Vector2D( vecAside.x - nSignX * 0.5f, vecGrid.y + nSignY * flStretch ) );
	}

	if ( corner.m_nAround == 3 )
	{
		// inner corner of a building
		corner.m_vecOut.NormalizeInPlace();
		return CornerOut( corner, vecGrid - corner.m_vecOut * 12.0f, vecGrid + corner.m_vecOut * flStretch );
	}

	// along a wall both squares use the same distance
	corner.m_vecOut *= 0.5f;
	const float flLine = DotProduct2D( vecGrid, corner.m_vecOut );
	float flFrom = flLine;
	for ( int i = 0; i < 4; i++ )
	{
		const int iThis = corner.m_iAround[i & 1][i >> 1];
		if ( iThis >= 0 )
			flFrom = MIN( flFrom, DotProduct2D( Vector2D( m_Squares[iThis].X(), m_Squares[iThis].Y() ), corner.m_vecOut ) );
	}
	return CornerOut( corner, vecGrid + corner.m_vecOut * ( flFrom - flLine ), vecGrid + corner.m_vecOut * flStretch );
}

void CDynamesh::ShowSquare( int iSquare, DynaViewSquare_t &view )
{
	static const int s_nSignX[4] = { -1, 1, 1, -1 };
	static const int s_nSignY[4] = { -1, -1, 1, 1 };
	view.m_nGround = m_Squares[iSquare].m_nGround;
	for ( int iCorner = 0; iCorner < 4; iCorner++ )
		view.m_vecCorner[iCorner] = ShapeCorner( iSquare, s_nSignX[iCorner], s_nSignY[iCorner] );
}
