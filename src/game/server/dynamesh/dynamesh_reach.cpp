// Flood fill of everything a bot can reach. Runs after the routes are done.

#include "cbase.h"
#include "dynamesh/dynamesh_internal.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

// squares between clock checks
static const int kSquaresAtOnce = 32;

static const float kBeside = DYNAMESH_SQUARE_SIZE * 1.6f;

static const float kWorthFalling = 400.0f;

CDynameshReach::CDynameshReach()
{
	m_flKnown = 0.0f;
	m_bLooking = false;
	m_bBack = false;
	m_iListed = 0;
}

CDynameshReach::~CDynameshReach()
{
	if ( m_bLooking )
		g_Dynamesh.RemoveReach( this );
}

void CDynameshReach::Clear( void )
{
	if ( m_bLooking )
		g_Dynamesh.RemoveReach( this );
	m_bLooking = false;
	m_flKnown = 0.0f;
	m_Squares.Purge();
	m_Next.Purge();
	m_Open.Purge();
	m_FirstStep.Purge();
	m_Steps.Purge();
}

void CDynamesh::AddReach( CDynameshReach *pReach )
{
	if ( m_Reaching.Find( pReach ) < 0 )
		m_Reaching.AddToTail( pReach );
}

void CDynameshReach::Look( const Vector &vecFrom )
{
	if ( m_bLooking || !g_Dynamesh.IsActive() )
		return;

	int iFrom = g_Dynamesh.NearestSquare( vecFrom, 48.0f, 24.0f, 32.0f );
	if ( iFrom < 0 )
	{
		g_Dynamesh.Seed( vecFrom );
		iFrom = g_Dynamesh.NearestSquare( vecFrom, 128.0f, 24.0f, 96.0f );
	}
	if ( iFrom < 0 )
		return;

	m_Next.RemoveAll();
	m_Open.RemoveAll();
	Reach( iFrom, 0.0f, false, false );
	m_bLooking = true;
	m_bBack = false;
	g_Dynamesh.AddReach( this );
}

void CDynameshReach::LookBack( const Vector &vecMins, const Vector &vecMaxs )
{
	if ( m_bLooking || !g_Dynamesh.IsActive() )
		return;

	m_flKnown = 0.0f;
	m_Next.RemoveAll();
	m_Open.RemoveAll();
	const int nX1 = CDynamesh::ColumnOf( vecMaxs.x ), nY1 = CDynamesh::ColumnOf( vecMaxs.y );
	for ( int nY = CDynamesh::ColumnOf( vecMins.y ); nY <= nY1; nY++ )
	{
		for ( int nX = CDynamesh::ColumnOf( vecMins.x ); nX <= nX1; nX++ )
		{
			for ( int i = g_Dynamesh.FirstInColumn( nX, nY ); i >= 0; i = g_Dynamesh.GetSquare( i ).m_iNext )
			{
				const float flZ = g_Dynamesh.GetSquare( i ).m_flZ;
				if ( flZ >= vecMins.z && flZ <= vecMaxs.z )
					Reach( i, 0.0f, false, false );
			}
		}
	}
	if ( !m_Open.Count() )
		return;

	m_iListed = 0;
	m_Steps.RemoveAll();
	m_FirstStep.SetCount( g_Dynamesh.m_Squares.Top() );
	FOR_EACH_VEC( m_FirstStep, i )
		m_FirstStep[i] = -1;
	m_bLooking = m_bBack = true;
	g_Dynamesh.AddReach( this );
}

bool CDynameshReach::ListSteps( double flUntil )
{
	DynaStep_t steps[DYNA_MOST_STEPS];
	while ( m_iListed < m_FirstStep.Count() )
	{
		for ( int n = 0; n < kSquaresAtOnce && m_iListed < m_FirstStep.Count(); n++ )
		{
			const int iFrom = m_iListed++;
			if ( !g_Dynamesh.GetSquare( iFrom ).IsAlive() )
				continue;
			const int nSteps = g_Dynamesh.CollectSteps( iFrom, steps );
			for ( int i = 0; i < nSteps; i++ )
			{
				if ( steps[i].m_iTo >= m_FirstStep.Count() )
					continue;
				Step_t step = { iFrom, m_FirstStep[steps[i].m_iTo] };
				m_FirstStep[steps[i].m_iTo] = m_Steps.AddToTail( step );
			}
		}
		if ( Plat_FloatTime() >= flUntil )
			return m_iListed >= m_FirstStep.Count();
	}
	return true;
}

void CDynameshReach::Reach( int iSquare, float flCost, bool bFell, bool bHurt )
{
	const DynaSquare_t &square = g_Dynamesh.GetSquare( iSquare );
	if ( ( square.m_nFlags & DYNA_SF_DEADLY ) && flCost > 0.0f )
		return;

	const int nKnown = m_Next.Count();
	if ( iSquare >= nKnown )
	{
		m_Next.SetCountNonDestructively( MAX( iSquare + 1, g_Dynamesh.m_Squares.Top() ) );
		for ( int i = nKnown; i < m_Next.Count(); i++ )
		{
			m_Next[i].m_flCost = -1.0f;
			m_Next[i].m_nSerial = 0;
			m_Next[i].m_bDone = m_Next[i].m_bFell = m_Next[i].m_bHurt = false;
		}
	}

	Square_t &there = m_Next[iSquare];
	if ( there.m_flCost >= 0.0f && there.m_flCost <= flCost )
		return;
	there.m_flCost = flCost;
	there.m_nSerial = square.m_nSerial;
	there.m_bFell = bFell;
	there.m_bHurt = bHurt || ( square.m_nFlags & DYNA_SF_HURT );
	Dyna_HeapPush( m_Open, iSquare, flCost );
}

bool CDynameshReach::Work( double flUntil )
{
	if ( m_bBack && m_iListed < m_FirstStep.Count() && !ListSteps( flUntil ) )
		return false;

	DynaStep_t steps[DYNA_MOST_STEPS];
	while ( m_Open.Count() )
	{
		for ( int n = 0; n < kSquaresAtOnce && m_Open.Count(); n++ )
		{
			const int iSquare = Dyna_HeapPop( m_Open );
			if ( m_Next[iSquare].m_bDone || !g_Dynamesh.GetSquare( iSquare ).IsAlive() )
				continue;
			m_Next[iSquare].m_bDone = true;

			if ( m_bBack )
			{
				for ( int i = ( iSquare < m_FirstStep.Count() ) ? m_FirstStep[iSquare] : -1; i >= 0; i = m_Steps[i].m_iNext )
					Reach( m_Steps[i].m_iFrom, 1.0f, false, false );
				continue;
			}

			const float flCost = m_Next[iSquare].m_flCost;
			const bool bFell = m_Next[iSquare].m_bFell, bHurt = m_Next[iSquare].m_bHurt;
			const int nSteps = g_Dynamesh.CollectSteps( iSquare, steps );
			for ( int i = 0; i < nSteps; i++ )
			{
				// things that can be toggled are only blocked for now
				if ( g_Dynamesh.IsLifted( steps[i].m_iTo ) )
					continue;
				const bool bOneWay = steps[i].m_iHop >= 0 && g_Dynamesh.IsOneWay( g_Dynamesh.GetHop( steps[i].m_iHop ) );
				const bool bHurts = steps[i].m_iHop >= 0 && g_Dynamesh.GetHop( steps[i].m_iHop ).m_bHurt;
				Reach( steps[i].m_iTo, flCost + steps[i].m_flCost, bFell || bOneWay, bHurt || bHurts );
			}
		}
		if ( m_Open.Count() && Plat_FloatTime() >= flUntil )
			return false;
	}

	m_Squares.Swap( m_Next );
	m_Next.RemoveAll();
	m_FirstStep.Purge();
	m_Steps.Purge();
	m_flKnown = gpGlobals->curtime;
	m_bLooking = false;
	return true;
}

bool CDynameshReach::IsReached( int iSquare ) const
{
	return iSquare < m_Squares.Count() && m_Squares[iSquare].m_flCost >= 0.0f && g_Dynamesh.IsSquare( iSquare, m_Squares[iSquare].m_nSerial );
}

void CDynameshReach::CollectPlaces( const Vector &vecMins, const Vector &vecMaxs, CUtlVector< DynaPlace_t > &places, int nMost ) const
{
	places.RemoveAll();
	if ( !IsKnown() || !g_Dynamesh.IsActive() )
		return;

	const int nX1 = CDynamesh::ColumnOf( vecMaxs.x ), nY1 = CDynamesh::ColumnOf( vecMaxs.y );
	for ( int nY = CDynamesh::ColumnOf( vecMins.y ); nY <= nY1; nY++ )
	{
		for ( int nX = CDynamesh::ColumnOf( vecMins.x ); nX <= nX1; nX++ )
		{
			for ( int i = g_Dynamesh.FirstInColumn( nX, nY ); i >= 0; i = g_Dynamesh.GetSquare( i ).m_iNext )
			{
				const Vector vecPos = g_Dynamesh.GetSquare( i ).Pos();
				if ( vecPos.z < vecMins.z || vecPos.z > vecMaxs.z || vecPos.x < vecMins.x || vecPos.x > vecMaxs.x || vecPos.y < vecMins.y || vecPos.y > vecMaxs.y || !IsReached( i ) )
					continue;

				DynaPlace_t &place = places[places.AddToTail()];
				place.m_vecPos = vecPos;
				place.m_flFar = m_Squares[i].m_flCost;
				place.m_bNoWayBack = m_Squares[i].m_bFell;
				place.m_bHurts = m_Squares[i].m_bHurt;
				if ( places.Count() >= nMost )
					return;
			}
		}
	}
}

bool CDynameshReach::FindPlace( const Vector &vecMins, const Vector &vecMaxs, const Vector &vecNear, DynaPlace_t &place ) const
{
	CUtlVector< DynaPlace_t > places;
	CollectPlaces( vecMins, vecMaxs, places, 4096 );
	float flBest = FLT_MAX;
	FOR_EACH_VEC( places, i )
	{
		const float flApart = places[i].m_vecPos.DistToSqr( vecNear );
		if ( flApart < flBest )
		{
			flBest = flApart;
			place = places[i];
		}
	}
	return flBest < FLT_MAX;
}

bool CDynameshReach::NearestPlace( const Vector &vecGoal, DynaPlace_t &place ) const
{
	if ( !IsKnown() || !g_Dynamesh.IsActive() )
		return false;

	float flBest = FLT_MAX;
	FOR_EACH_VEC( m_Squares, i )
	{
		if ( m_Squares[i].m_flCost < 0.0f || !IsReached( i ) )
			continue;

		// height counts more
		const Vector vecPos = g_Dynamesh.GetSquare( i ).Pos();
		const float flLeft = vecPos.DistTo( vecGoal ) + fabsf( vecPos.z - vecGoal.z ) + ( m_Squares[i].m_bFell ? kWorthFalling : 0.0f );
		if ( flLeft < flBest )
		{
			flBest = flLeft;
			place.m_vecPos = vecPos;
			place.m_flFar = m_Squares[i].m_flCost;
			place.m_bNoWayBack = m_Squares[i].m_bFell;
			place.m_bHurts = m_Squares[i].m_bHurt;
		}
	}
	return flBest < FLT_MAX;
}

int CDynameshReach::WhatIsBeside( const Vector &vecMins, const Vector &vecMaxs ) const
{
	int nBeside = 0;
	if ( !IsKnown() || !g_Dynamesh.IsActive() )
		return nBeside;

	const int nX1 = CDynamesh::ColumnOf( vecMaxs.x + kBeside ), nY1 = CDynamesh::ColumnOf( vecMaxs.y + kBeside );
	for ( int nY = CDynamesh::ColumnOf( vecMins.y - kBeside ); nY <= nY1; nY++ )
	{
		for ( int nX = CDynamesh::ColumnOf( vecMins.x - kBeside ); nX <= nX1; nX++ )
		{
			for ( int i = g_Dynamesh.FirstInColumn( nX, nY ); i >= 0; i = g_Dynamesh.GetSquare( i ).m_iNext )
			{
				const float flZ = g_Dynamesh.GetSquare( i ).m_flZ;
				if ( flZ > vecMins.z - g_Dynamesh.Mover().m_flDuckHeight && flZ < vecMaxs.z + g_Dynamesh.Mover().m_flStep )
					nBeside |= IsReached( i ) ? DYNA_BESIDE_REACHED : DYNA_BESIDE_OTHERS;
			}
		}
	}
	return nBeside;
}