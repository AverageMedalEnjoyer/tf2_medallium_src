// Things only one bot can bump into and stand on, like an Engineer's own sentry gun.

#include "cbase.h"
#include "dynamesh/dynamesh_internal.h"
#include "collisionutils.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static const float kLookDelay = 0.25f;
static const float kRetryDelay = 5.0f;
static const float kFacing = 20.0f;			// jumps go straight at it
static const float kReach = 40.0f;
static const float kLiftOff = 8.0f;
static const float kSpare = 2.0f;

bool CDynamesh::IsInPerch( const DynaPerch_t &perch, const Vector &vecPos ) const
{
	const float flBody = m_Mover.m_flHalfWidth - 0.5f;
	return vecPos.x > perch.m_vecMins.x - flBody && vecPos.x < perch.m_vecMaxs.x + flBody && vecPos.y > perch.m_vecMins.y - flBody && vecPos.y < perch.m_vecMaxs.y + flBody &&
		vecPos.z > perch.m_vecMins.z - m_Mover.m_flHeight && vecPos.z < perch.m_vecMaxs.z - 4.0f;
}

bool CDynamesh::IsInPerch( const Vector &vecPos ) const
{
	FOR_EACH_VEC( m_Perches, i )
	{
		if ( IsInPerch( m_Perches[i], vecPos ) )
			return true;
	}
	return false;
}

bool CDynamesh::IsInPerchOf( int iPlayer, const Vector &vecPos ) const
{
	FOR_EACH_VEC( m_Perches, i )
	{
		if ( m_Perches[i].m_iPlayer == iPlayer && IsInPerch( m_Perches[i], vecPos ) )
			return true;
	}
	return false;
}

bool CDynamesh::CrossesPerch( int iPlayer, const Vector &vecFrom, const Vector &vecTo ) const
{
	const float flBody = m_Mover.m_flHalfWidth - 0.5f;
	FOR_EACH_VEC( m_Perches, i )
	{
		const DynaPerch_t &perch = m_Perches[i];
		if ( perch.m_iPlayer != iPlayer || MIN( vecFrom.z, vecTo.z ) > perch.m_vecMaxs.z - 4.0f || MAX( vecFrom.z, vecTo.z ) < perch.m_vecMins.z - m_Mover.m_flHeight )
			continue;

		const Vector vecMins( perch.m_vecMins.x - flBody, perch.m_vecMins.y - flBody, -1.0f );
		const Vector vecMaxs( perch.m_vecMaxs.x + flBody, perch.m_vecMaxs.y + flBody, 1.0f );
		if ( IsBoxIntersectingRay( vecMins, vecMaxs, Vector( vecFrom.x, vecFrom.y, 0 ), Vector( vecTo.x - vecFrom.x, vecTo.y - vecFrom.y, 0 ) ) )
			return true;
	}
	return false;
}

// the square on top, if this point is on it
int CDynamesh::PerchUnder( int iPlayer, const Vector &vecPos ) const
{
	FOR_EACH_VEC( m_Perches, i )
	{
		const DynaPerch_t &perch = m_Perches[i];
		if ( perch.m_iPlayer == iPlayer && perch.m_iSquare >= 0 && fabsf( vecPos.z - perch.m_vecMaxs.z ) < 4.0f &&
			 IsInPerch( perch, Vector( vecPos.x, vecPos.y, perch.m_vecMins.z ) ) )
			return perch.m_iSquare;
	}
	return -1;
}

// a goal inside it can't be reached, go to the closest side
Vector CDynamesh::BesidePerch( int iPlayer, const Vector &vecGoal, const Vector &vecFrom )
{
	FOR_EACH_VEC( m_Perches, i )
	{
		const DynaPerch_t &perch = m_Perches[i];
		if ( perch.m_iPlayer != iPlayer || !IsInPerch( perch, vecGoal ) )
			continue;

		const Vector vecMiddle = ( perch.m_vecMins + perch.m_vecMaxs ) * 0.5f;
		Vector vecBest = vecGoal;
		float flBest = FLT_MAX;
		for ( int iSide = 0; iSide < DYNA_SIDES; iSide++ )
		{
			const float flOut = ( g_DynaSideX[iSide] ? perch.m_vecMaxs.x - perch.m_vecMins.x : perch.m_vecMaxs.y - perch.m_vecMins.y ) * 0.5f + m_Mover.m_flHalfWidth + kSpare;
			const Vector vecBeside( vecMiddle.x + g_DynaSideX[iSide] * flOut, vecMiddle.y + g_DynaSideY[iSide] * flOut, vecGoal.z );
			const int iSquare = NearestSquare( vecBeside, DYNAMESH_SQUARE_SIZE, 32.0f, 32.0f );
			if ( iSquare < 0 || IsInPerch( perch, m_Squares[iSquare].Pos() ) )
				continue;

			const float flApart = ( vecBeside - vecFrom ).Length2DSqr();
			if ( flApart < flBest )
			{
				flBest = flApart;
				vecBest = m_Squares[iSquare].Pos();
			}
		}
		return vecBest;
	}
	return vecGoal;
}

void CDynamesh::PerchChanged( const DynaPerch_t &perch )
{
	const int nX0 = ColumnOf( perch.m_vecMins.x ) - 1, nX1 = ColumnOf( perch.m_vecMaxs.x ) + 1;
	const int nY0 = ColumnOf( perch.m_vecMins.y ) - 1, nY1 = ColumnOf( perch.m_vecMaxs.y ) + 1;
	for ( int nY = nY0; nY <= nY1; nY++ )
	{
		for ( int nX = nX0; nX <= nX1; nX++ )
		{
			const int iFirst = FirstInColumn( nX, nY );
			if ( iFirst >= 0 )
				Touched( m_Squares[iFirst] );
		}
	}

	FOR_EACH_VEC( m_Routes, i )
	{
		if ( m_Routes[i]->m_Rider.m_iPlayer == perch.m_iPlayer )
			m_Routes[i]->m_bReplan = true;
	}
}

void CDynamesh::RemovePerch( int iPerch )
{
	const DynaPerch_t perch = m_Perches[iPerch];
	m_Perches.Remove( iPerch );
	if ( perch.m_iSquare >= 0 && IsSquare( perch.m_iSquare, perch.m_nSerial ) )
		RemoveSquare( perch.m_iSquare );
	PerchChanged( perch );
}

void CDynamesh::LinkPerch( DynaPerch_t &perch )
{
	perch.m_iSquare = -1;
	perch.m_flLinked = gpGlobals->curtime;

	const Vector vecTop( ( perch.m_vecMins.x + perch.m_vecMaxs.x ) * 0.5f, ( perch.m_vecMins.y + perch.m_vecMaxs.y ) * 0.5f, perch.m_vecMaxs.z );
	const Vector vecUp( 0, 0, 0.1f );
	const bool bCrouch = !Fits( vecTop + vecUp, m_Mover.m_flHeight );
	if ( bCrouch && !Fits( vecTop + vecUp, m_Mover.m_flDuckHeight ) )
		return;

	DynaFloor_t floor;
	floor.m_vecNormal.Init( 0, 0, 1 );
	floor.m_bGood = true;
	const int iTop = NewSquare( vecTop, floor, bCrouch );
	if ( iTop < 0 )
		return;
	m_Squares[iTop].m_nFlags |= DYNA_SF_EXPLORED;
	m_Squares[iTop].m_nLow |= DYNA_LOW_PERCH;
	m_Squares[iTop].m_nGround = DYNA_FLAT;
	perch.m_iSquare = iTop;
	perch.m_nSerial = m_Squares[iTop].m_nSerial;

	const Vector vecHalf = ( perch.m_vecMaxs - perch.m_vecMins ) * 0.5f;
	const float flJump = m_Mover.m_flJump - 1.0f;
	m_bUrgent = false;
	for ( int iSide = 0; iSide < DYNA_SIDES; iSide++ )
	{
		const Vector vecOut( g_DynaSideX[iSide], g_DynaSideY[iSide], 0 );
		const Vector vecSide( -vecOut.y, vecOut.x, 0 );
		const float flTouch = ( vecOut.x ? vecHalf.x : vecHalf.y ) + m_Mover.m_flHalfWidth + 0.5f;

		// the closest square in front of it
		int iBeside = -1;
		float flBeside = flTouch + kReach;
		const int nFar = (int)( flBeside / DYNAMESH_SQUARE_SIZE ) + 1;
		for ( int nY = m_Squares[iTop].m_nY - nFar; nY <= m_Squares[iTop].m_nY + nFar; nY++ )
		{
			for ( int nX = m_Squares[iTop].m_nX - nFar; nX <= m_Squares[iTop].m_nX + nFar; nX++ )
			{
				for ( int i = FirstInColumn( nX, nY ); i >= 0; i = m_Squares[i].m_iNext )
				{
					const DynaSquare_t &square = m_Squares[i];
					const Vector vecTo = square.Pos() - vecTop;
					const float flOut = vecTo.Dot( vecOut );
					if ( i == iTop || flOut < flTouch - 1.0f || flOut >= flBeside || fabsf( vecTo.Dot( vecSide ) ) > kFacing || vecTo.z > -m_Mover.m_flStep || -vecTo.z > m_Mover.m_flMostDrop ||
						 ( square.m_nFlags & DYNA_SF_CROUCH ) || square.Swims() )
						continue;
					iBeside = i;
					flBeside = flOut;
				}
			}
		}

		if ( iBeside >= 0 )
		{
			const Vector vecBeside = m_Squares[iBeside].Pos();
			const float flUp = vecTop.z - vecBeside.z;
			trace_t tr;
			Sweep( vecBeside + vecUp, vecBeside + vecUp + Vector( 0, 0, flJump ), m_Mover.m_flHeight, tr );
			if ( !tr.startsolid && flJump * tr.fraction >= kLiftOff && flJump * tr.fraction + m_Mover.m_flDuckLift - kSpare >= flUp )
			{
				Sweep( Vector( vecBeside.x, vecBeside.y, vecTop.z + 1.0f ), vecTop + Vector( 0, 0, 1 ), m_Mover.m_flDuckHeight, tr );
				if ( !tr.startsolid && tr.fraction >= 1.0f )
				{
					Vector vecTakeOff = vecBeside - vecOut * ( ( vecBeside - vecTop ).Dot( vecOut ) - flTouch );
					NewHop( iBeside, iTop, ( flUp < flJump - 1.0f ) ? DYNA_JUMP : DYNA_DUCKJUMP, vecTakeOff, vecTop, vecTop.z );
				}
			}

			Sweep( vecTop + vecUp, Vector( vecBeside.x, vecBeside.y, vecTop.z + 0.1f ), m_Mover.m_flHeight, tr );
			if ( !tr.startsolid && tr.fraction >= 1.0f && FitsDown( Vector( vecBeside.x, vecBeside.y, vecTop.z ), vecBeside.z ) )
				NewHop( iTop, iBeside, DYNA_DROP, vecTop + vecOut * ( flTouch - m_Mover.m_flHalfWidth ), vecBeside, vecTop.z );
		}

		// from there on up
		if ( bCrouch )
			continue;
		Vector vecAt = vecTop;
		const DynaWalk_t nWalk = Walk( vecAt, vecTop.x + vecOut.x * ( flTouch + 8.0f ), vecTop.y + vecOut.y * ( flTouch + 8.0f ), m_Mover.m_flHeight, floor );
		if ( nWalk == DYNA_WALK_WALL )
			TryJump( iTop, iSide, Vector( vecAt.x, vecAt.y, vecTop.z ) );
		else if ( nWalk == DYNA_WALK_EDGE )
			TryLeap( iTop, g_DynaSideX[iSide], g_DynaSideY[iSide], perch.m_vecMins.z );
		else if ( nWalk == DYNA_WALK_THERE )
		{
			const int iThere = LandAt( vecAt, floor.m_vecNormal );
			if ( iThere >= 0 && iThere != iTop )
			{
				NewHop( iTop, iThere, DYNA_DROP, vecTop + vecOut * ( flTouch - m_Mover.m_flHalfWidth ), m_Squares[iThere].Pos(), vecTop.z );
				NewHop( iThere, iTop, DYNA_DROP, m_Squares[iThere].Pos(), vecTop, m_Squares[iThere].m_flZ );
			}
		}
	}

	for ( int i = m_Squares[iTop].m_iHopsOut; i >= 0; i = m_Hops[i].m_iNext )
		m_Hops[i].m_nOwner = perch.m_iPlayer;
	for ( int i = m_Squares[iTop].m_iHopsIn; i >= 0; i = m_Hops[i].m_iNextIn )
		m_Hops[i].m_nOwner = perch.m_iPlayer;
}

void CDynamesh::LookForPerches( void )
{
	if ( m_bScanning || ( gpGlobals->curtime < m_flNextPerch && m_flNextPerch < gpGlobals->curtime + 1.0f ) )
		return;
	m_flNextPerch = gpGlobals->curtime + kLookDelay;

	CUtlVector< DynaPerch_t > perches;
	m_pHost->ListPerches( perches );

	for ( int i = m_Perches.Count() - 1; i >= 0; i-- )
	{
		const DynaPerch_t &known = m_Perches[i];
		const bool bCutOff = known.m_iSquare < 0 || !IsSquare( known.m_iSquare, known.m_nSerial ) || m_Squares[known.m_iSquare].m_iHopsIn < 0;
		bool bStays = !bCutOff || gpGlobals->curtime < known.m_flLinked + kRetryDelay;
		if ( bStays )
		{
			bStays = false;
			for ( int j = perches.Count() - 1; j >= 0 && !bStays; j-- )
			{
				if ( perches[j].m_hEntity != known.m_hEntity || perches[j].m_iPlayer != known.m_iPlayer || perches[j].m_vecMins.DistToSqr( known.m_vecMins ) >= 1.0f || perches[j].m_vecMaxs.DistToSqr( known.m_vecMaxs ) >= 1.0f )
					continue;
				perches.FastRemove( j );
				bStays = true;
			}
		}
		if ( !bStays )
			RemovePerch( i );
	}

	FOR_EACH_VEC( perches, i )
	{
		LinkPerch( perches[i] );
		m_Perches.AddToTail( perches[i] );
		PerchChanged( perches[i] );
	}
}
