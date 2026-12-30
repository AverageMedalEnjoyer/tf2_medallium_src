// Movement checks with a real player hull: walk, crouch, jump, leap gaps, drop.

#include "cbase.h"
#include "dynamesh/dynamesh_internal.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

// same limit as gamemovement
static const float kSteepest = 0.7f;

static const float kLevel = 0.985f;

static const float kHoleStep = 4.0f;

// for doorways that don't line up with the grid
static const float kSidestep = 12.0f;

static const float kFoothold = 14.0f;

static const float kPushOff = 58.0f;		// hardly gets any further from standing against a wall

static const float kDitch = 24.0f;
static const float kBeside = 10.0f;			// nothing under the feet for this far, only under a corner
static const float kWellOn = 6.0f;
static const float kRoomAround = 48.0f;
static const float kOffBrink = 36.0f;		// both feet on the ground
static const float kMostAside = 14.0f;

// only count on this much of the speed, and land this much lower at most
static const float kLeapSpeed = 0.88f;
static const float kLeapMore = 1.06f;
static const float kLeapOff = 8.0f;
static const float kLeapDown = 150.0f;
static const float kLeapOut = 26.0f;
static const float kLanding = 40.0f;

// legs only come up once it's in the air, which needs headroom
static const float kHeadroom = 8.0f;

// Clip brushes over stairs and rubble are fine if there's real floor this far below. Otherwise it's the top of an invisible wall.
static const float kThinCover = 36.0f;

static const float kSlide = 64.0f;
static const int kMostSlides = 16;

static const float kDeepest = 1500.0f;
static const float kStep = 16.0f;
static const float kFallRange = 1200.0f;
static const float kFallOut = 40.0f;
static const float kFallSpread = 64.0f;

// squares
static const int kDoorDepth = 4;

// swimming, the first three are from gamemovement
static const float kOutPush = 300.0f;
static const float kOutReach = 30.0f;
static const float kOutRoom = 8.0f;			// above the eyes
static const float kOutStep = 5.0f;
static const float kOutAside = 6.0f;		// floats around a bit
static const float kOutSink = 24.0f;
static const float kDiveStep = 4.0f;
static const float kSwimStep = 16.0f;
static const float kUnderRoof = 12.0f;
static const float kForAir = 2.0f;			// close enough to the ceiling to breathe

// what floats and doesn't tip over when a player climbs on it
static const float kRaftMass = 500.0f;
static const float kRaftWide = 64.0f;

static bool Dyna_IsWater( const Vector &vecPos )
{
	return ( enginetrace->GetPointContents( vecPos ) & ( CONTENTS_WATER | CONTENTS_SLIME ) ) != 0;
}

bool CDynaFilter::ShouldHitEntity( IHandleEntity *pHandleEntity, int contentsMask )
{
	return g_Dynamesh.IsInTheWay( EntityFromEntityHandle( pHandleEntity ), m_bDoorsOpen );
}

// positions are at the feet
void CDynamesh::Sweep( const Vector &vecFrom, const Vector &vecTo, float flHeight, trace_t &tr )
{
	const float flHalf = m_Mover.m_flHalfWidth;
	Ray_t ray;
	ray.Init( vecFrom, vecTo, Vector( -flHalf, -flHalf, 0 ), Vector( flHalf, flHalf, flHeight ) );
	enginetrace->TraceRay( ray, MASK_PLAYERSOLID, &m_Filter, &tr );
	m_nTraces++;
}

bool CDynamesh::IsBlocked( const Vector &vecFrom, const Vector &vecTo, float flNear )
{
	const Vector vecStart = vecFrom + Vector( 0, 0, m_Mover.m_flStep );
	const Vector vecEnd( vecTo.x, vecTo.y, vecStart.z );
	trace_t tr;
	Sweep( vecStart, vecEnd, m_Mover.m_flDuckHeight - m_Mover.m_flStep, tr );
	return !tr.startsolid && tr.fraction < 1.0f && tr.endpos.DistTo( vecEnd ) > flNear;
}

bool CDynamesh::Fits( const Vector &vecPos, float flHeight )
{
	trace_t tr;
	Sweep( vecPos, vecPos, flHeight, tr );
	return !tr.startsolid && !tr.allsolid;
}

// a sweep can end up inside of terrain without hitting it
bool CDynamesh::CanSwim( const Vector &vecFrom, const Vector &vecTo )
{
	trace_t tr;
	Sweep( vecFrom, vecTo, m_Mover.m_flHeight, tr );
	if ( tr.startsolid || tr.fraction < 1.0f )
		return false;
	const int nSteps = MAX( 1, (int)( vecFrom.DistTo( vecTo ) / kSwimStep ) );
	for ( int i = 1; i <= nSteps; i++ )
	{
		if ( !Fits( vecFrom + ( vecTo - vecFrom ) * ( (float)i / nSteps ), m_Mover.m_flHeight ) )
			return false;
	}
	return true;
}

bool CDynamesh::IsFloor( const trace_t &tr ) const
{
	return !tr.startsolid && tr.fraction < 1.0f && tr.plane.normal.z >= kSteepest;
}

// how much higher the box is than the middle of a slope
float CDynamesh::Tilt( const Vector &vecNormal ) const
{
	return m_Mover.m_flHalfWidth * ( fabsf( vecNormal.x ) + fabsf( vecNormal.y ) ) / MAX( vecNormal.z, 0.1f );
}

bool CDynamesh::Underfoot( const Vector &vecAt, float flDown, trace_t &tr )
{
	Ray_t ray;
	ray.Init( vecAt + Vector( 0, 0, 1 ), vecAt - Vector( 0, 0, flDown ) );
	enginetrace->TraceRay( ray, MASK_PLAYERSOLID, &m_Filter, &tr );
	m_nTraces++;
	return !tr.startsolid && tr.fraction < 1.0f;
}

// which part of the box holds it up, the nearest to the middle
bool CDynamesh::FindTouch( const Vector &vecAt, Vector2D &vecTouch )
{
	vecTouch.Init();
	for ( float flSize = m_Mover.m_flHalfWidth * 0.5f; flSize > 0.75f; flSize *= 0.5f )
	{
		Vector2D vecBest;
		float flBest = FLT_MAX;
		for ( int i = 0; i < 4; i++ )
		{
			const Vector2D vecPart( vecTouch.x + ( ( i & 1 ) ? flSize : -flSize ), vecTouch.y + ( ( i & 2 ) ? flSize : -flSize ) );
			if ( vecPart.LengthSqr() >= flBest )
				continue;

			Ray_t ray;
			ray.Init( vecAt + Vector( 0, 0, 1 ), vecAt - Vector( 0, 0, 2 ), Vector( vecPart.x - flSize, vecPart.y - flSize, 0 ), Vector( vecPart.x + flSize, vecPart.y + flSize, 1 ) );
			trace_t tr;
			enginetrace->TraceRay( ray, MASK_PLAYERSOLID, &m_Filter, &tr );
			m_nTraces++;
			if ( tr.startsolid || tr.fraction >= 1.0f )
				continue;
			vecBest = vecPart;
			flBest = vecPart.LengthSqr();
		}
		if ( flBest == FLT_MAX )
			return false;
		vecTouch = vecBest;
	}
	return true;
}

// The box can hang on an edge with nothing under its feet. Moves it over what it's on, false if that's too narrow or too steep.
bool CDynamesh::StepOnto( Vector &vecAt, Vector &vecNormal, float flBelow, bool bStay )
{
	trace_t tr;
	if ( Underfoot( vecAt, flBelow + Tilt( vecNormal ), tr ) && tr.plane.normal.z >= kSteepest )
		return true;

	Vector2D vecTouch;
	if ( !FindTouch( vecAt, vecTouch ) )
		return false;

	Vector2D vecOn = vecTouch;
	Vector2DNormalize( vecOn );
	const float flStep = m_Mover.m_flStep;
	for ( int nTry = 0; nTry < 4; nTry++ )
	{
		// the last one is for fences and pipes, that's as good as it gets
		const bool bNarrow = ( nTry == 3 );
		const Vector2D vecMove = vecTouch + vecOn * ( bNarrow ? 0.0f : kWellOn * ( 1.0f - nTry * 0.5f ) );
		Vector vecThere( vecAt.x + vecMove.x, vecAt.y + vecMove.y, vecAt.z );
		if ( bStay && ( ColumnOf( vecThere.x ) != ColumnOf( vecAt.x ) || ColumnOf( vecThere.y ) != ColumnOf( vecAt.y ) ) )
			continue;

		trace_t rest;
		Sweep( vecThere + Vector( 0, 0, flStep ), vecThere - Vector( 0, 0, flStep ), m_Mover.m_flDuckHeight, rest );
		if ( rest.startsolid )
			Sweep( vecThere + Vector( 0, 0, 1 ), vecThere - Vector( 0, 0, flStep ), m_Mover.m_flDuckHeight, rest );
		if ( !IsFloor( rest ) )
			continue;
		if ( !bNarrow && ( !Underfoot( rest.endpos, 2.0f + Tilt( rest.plane.normal ), tr ) || tr.plane.normal.z < kSteepest ) )
			continue;

		const Vector vecUp( 0, 0, MAX( rest.endpos.z - vecAt.z, 0.0f ) + 0.1f );
		Sweep( vecAt + vecUp, Vector( vecThere.x, vecThere.y, vecAt.z ) + vecUp, m_Mover.m_flDuckHeight, tr );
		if ( tr.startsolid || tr.fraction < 1.0f )
			continue;
		vecAt = rest.endpos;
		vecNormal = rest.plane.normal;
		m_nMovedOver++;
		return !bNarrow;
	}
	return false;
}

// to a better place in the same column
void CDynamesh::MoveSquare( int iSquare, const Vector &vecAt, const Vector &vecNormal )
{
	DynaSquare_t &square = m_Squares[iSquare];
	const Vector vecWas = square.Pos();
	square.m_nOffX = (signed char)RoundFloatToInt( ( vecAt.x - MiddleOf( square.m_nX ) ) * 4.0f );
	square.m_nOffY = (signed char)RoundFloatToInt( ( vecAt.y - MiddleOf( square.m_nY ) ) * 4.0f );
	square.m_flZ = vecAt.z;
	square.m_nNormalX = (signed char)( vecNormal.x * 100.0f );
	square.m_nNormalY = (signed char)( vecNormal.y * 100.0f );
	square.m_nLow |= DYNA_LOW_MOVED;
	square.m_nFlags &= ~DYNA_SF_CROUCH;
	if ( !Fits( vecAt + Vector( 0, 0, 0.1f ), m_Mover.m_flHeight ) )
		square.m_nFlags |= DYNA_SF_CROUCH;
	for ( int i = square.m_iHopsIn; i >= 0; i = m_Hops[i].m_iNextIn )
	{
		if ( m_Hops[i].m_vecLand == vecWas )
			m_Hops[i].m_vecLand = square.Pos();
	}
	Touched( square );
	Queue( iSquare, m_bUrgent );
}

// real floor, or the top of a playerclip?
bool CDynamesh::IsReal( const trace_t &tr )
{
	const int nSolid = MASK_PLAYERSOLID & ~CONTENTS_PLAYERCLIP;
	if ( !( tr.contents & CONTENTS_PLAYERCLIP ) || ( tr.contents & nSolid ) )
		return true;

	const float flHalf = m_Mover.m_flHalfWidth;
	Ray_t ray;
	ray.Init( tr.endpos, tr.endpos - Vector( 0, 0, kThinCover ), Vector( -flHalf, -flHalf, 0 ), Vector( flHalf, flHalf, 1 ) );
	trace_t under;
	enginetrace->TraceRay( ray, nSolid, &m_Filter, &under );
	m_nTraces++;
	return under.startsolid || under.fraction < 1.0f;
}

// waist deep: gamemovement swims from there on
bool CDynamesh::SwimsAt( const Vector &vecPos ) const
{
	return Dyna_IsWater( vecPos + Vector( 0, 0, m_Mover.m_flHeight * DYNA_WAIST ) );
}

// flWet: a height that's in the water. flSurface is FLT_MAX if there's no air above.
void CDynamesh::LookUp( const Vector &vecPos, float flWet, float &flCeiling, float &flSurface )
{
	flCeiling = TopOf( vecPos );
	flSurface = FLT_MAX;

	float flDry = flCeiling + m_Mover.m_flHeight * DYNA_EYES;
	if ( flCeiling <= vecPos.z || Dyna_IsWater( Vector( vecPos.x, vecPos.y, flDry ) ) )
		return;
	for ( int i = 0; i < 12; i++ )
	{
		const float flMiddle = ( flWet + flDry ) * 0.5f;
		( Dyna_IsWater( Vector( vecPos.x, vecPos.y, flMiddle ) ) ? flWet : flDry ) = flMiddle;
	}
	flSurface = flWet;
}

// Too deep to stand? Then flZ is where the feet are when it floats there, as high up as it gets. Off the ceiling, or it gets caught on that.
bool CDynamesh::FloatsAt( const Vector &vecPos, float &flZ )
{
	const float flUnder = m_Mover.m_flHeight * DYNA_FLOAT;
	if ( !Dyna_IsWater( vecPos + Vector( 0, 0, flUnder ) ) || !Fits( vecPos + Vector( 0, 0, 0.1f ), m_Mover.m_flHeight ) )
		return false;

	float flCeiling, flSurface;
	LookUp( vecPos, vecPos.z + flUnder, flCeiling, flSurface );
	const float flRoom = ( flSurface == FLT_MAX ) ? kUnderRoof : kForAir;
	flZ = flSurface - flUnder;
	if ( flSurface != FLT_MAX && flZ <= flCeiling - flRoom )
		return true;

	flZ = flCeiling - MIN( flRoom, ( flCeiling - BottomOf( vecPos ) ) * 0.5f );
	return true;
}

float CDynamesh::TopOf( const Vector &vecPos )
{
	trace_t tr;
	Sweep( vecPos + Vector( 0, 0, 0.1f ), vecPos + Vector( 0, 0, kDeepest ), m_Mover.m_flHeight, tr );
	return tr.startsolid ? vecPos.z : tr.endpos.z;
}

float CDynamesh::BottomOf( const Vector &vecPos )
{
	trace_t tr;
	Sweep( vecPos + Vector( 0, 0, 0.1f ), vecPos - Vector( 0, 0, kDeepest ), m_Mover.m_flHeight, tr );
	return tr.startsolid ? vecPos.z : tr.endpos.z;
}

// Any depth is fine into water, and that's where it ends.
void CDynamesh::Fall( const Vector &vecFrom, float flFromZ, float flHeight, trace_t &tr )
{
	Sweep( vecFrom, Vector( vecFrom.x, vecFrom.y, flFromZ - m_Mover.m_flMostDrop ), flHeight, tr );
	if ( tr.startsolid )
		return;
	if ( tr.fraction >= 1.0f )
	{
		trace_t deep;
		Sweep( tr.endpos, tr.endpos - Vector( 0, 0, kDeepest ), flHeight, deep );
		if ( deep.startsolid || deep.fraction >= 1.0f || !( enginetrace->GetPointContents( deep.endpos + Vector( 0, 0, 12 ) ) & CONTENTS_WATER ) )
			return;
		tr = deep;
	}

	float flZ;
	if ( FloatsAt( tr.endpos, flZ ) && flZ > tr.endpos.z )
	{
		tr.endpos.z = flZ;
		tr.plane.normal.Init( 0, 0, 1 );
		tr.contents = CONTENTS_WATER;
	}
}

// how high above the water it gets its feet
float CDynamesh::SwimOut( void ) const
{
	const float flGravity = MAX( 1.0f, m_Mover.m_flGravity ), flWaist = m_Mover.m_flHeight * DYNA_WAIST;
	const float flUp = ( kOutPush * kOutPush - flGravity * flWaist ) / ( 2.0f * flGravity ) + m_Mover.m_flDuckLift - 3.0f;
	return MIN( flUp, m_Mover.m_flHeight * DYNA_EYES + kOutRoom - flWaist - 1.0f );
}

// Something to climb onto and nothing above it? It drifts while it floats, so that has to be true a bit to the side as well.
bool CDynamesh::CanClimbOut( const Vector &vecAt, const Vector &vecAhead, float flUp )
{
	// a wall is fine, that keeps it away
	if ( !Fits( vecAt, m_Mover.m_flHeight ) )
		return !Fits( vecAt - Vector( 0, 0, kOutSink ), m_Mover.m_flHeight );
	trace_t tr;
	const Vector vecUp = vecAt + Vector( 0, 0, flUp );
	Sweep( vecAt, vecUp, m_Mover.m_flHeight, tr );
	if ( tr.fraction < 1.0f )
		return false;
	Sweep( vecUp, vecUp + vecAhead, m_Mover.m_flHeight, tr );
	if ( tr.startsolid || tr.fraction < 1.0f )
		return false;
	const Vector vecWaist = vecAt + Vector( 0, 0, m_Mover.m_flHeight * 0.5f );
	Sweep( vecWaist, vecWaist + vecAhead, m_Mover.m_flHeight, tr );
	return !tr.startsolid && tr.fraction < 1.0f;
}

// Gamemovement pushes you out of the water if there's a ledge in front of your waist and room for all of you above it.
void CDynamesh::TrySwimOut( int iSquare, int iSide, const Vector &vecWall )
{
	const float flTall = m_Mover.m_flHeight, flWaist = flTall * 0.5f, flEyes = flTall * DYNA_EYES;
	const Vector vecAhead( g_DynaSideX[iSide] * kOutReach, g_DynaSideY[iSide] * kOutReach, 0 );
	const Vector vecAside( g_DynaSideY[iSide] * kOutAside, g_DynaSideX[iSide] * kOutAside, 0 );
	float flCeiling, flSurface;
	LookUp( vecWall, vecWall.z + flWaist, flCeiling, flSurface );
	if ( flSurface == FLT_MAX )
		return;

	for ( float flUnder = flTall * DYNA_WAIST + 1.0f; flUnder < flEyes; flUnder += kOutStep )
	{
		Vector vecAt( vecWall.x, vecWall.y, flSurface - flUnder );
		if ( !Fits( vecAt, flTall ) )
			continue;

		const float flUp = flEyes + kOutRoom;
		if ( !CanClimbOut( vecAt, vecAhead, flUp ) )
			continue;
		const bool bLeft = CanClimbOut( vecAt - vecAside, vecAhead, flUp ), bRight = CanClimbOut( vecAt + vecAside, vecAhead, flUp );
		if ( !bLeft || !bRight )
		{
			const Vector vecOff = vecAside * ( bLeft ? -1.0f : 1.0f );
			if ( ( !bLeft && !bRight ) || !Fits( vecAt + vecOff, flTall ) || !CanClimbOut( vecAt + vecOff * 2.0f, vecAhead, flUp ) )
				return;
			vecAt += vecOff;
		}

		trace_t tr;
		const Vector vecUp = vecAt + Vector( 0, 0, flUp );

		// the edge can be higher than what's behind it
		const Vector vecEdge = vecUp + vecAhead * 0.5f;
		Sweep( vecEdge, Vector( vecEdge.x, vecEdge.y, vecAt.z ), flTall, tr );
		const float flEdge = tr.startsolid ? vecUp.z : tr.endpos.z;
		Fall( vecUp + vecAhead, vecAt.z, flTall, tr );
		if ( !IsFloor( tr ) || !IsReal( tr ) || MAX( flEdge, tr.endpos.z ) > flSurface + SwimOut() )
			return;

		// small boats tip over
		IPhysicsObject *pBody = tr.m_pEnt ? tr.m_pEnt->VPhysicsGetObject() : NULL;
		if ( pBody && tr.m_pEnt->GetMoveType() == MOVETYPE_VPHYSICS && pBody->IsMoveable() )
		{
			Vector vecMins, vecMaxs;
			tr.m_pEnt->CollisionProp()->WorldSpaceAABB( &vecMins, &vecMaxs );
			if ( pBody->GetMass() < kRaftMass || MIN( vecMaxs.x - vecMins.x, vecMaxs.y - vecMins.y ) < kRaftWide )
				return;
		}

		Vector vecLand = tr.endpos, vecNormal = tr.plane.normal;
		if ( !SwimsAt( vecLand ) && !StepOnto( vecLand, vecNormal, kBeside, false ) )
			return;
		const int iLand = LandAt( vecLand, vecNormal );
		if ( iLand >= 0 )
			NewHop( iSquare, iLand, DYNA_SWIM, Vector( vecAt.x, vecAt.y, vecWall.z ), m_Squares[iLand].Pos(), MAX( flEdge, tr.endpos.z ) );
		return;
	}
}

// Ways through further down, under a bridge or into a tunnel. One square is enough for everything between a floor and the ceiling above it.
void CDynamesh::TryDive( int iSquare, int iSide )
{
	static const float flAside[] = { 0, kSidestep, -kSidestep };

	const Vector vecFrom = m_Squares[iSquare].Pos();
	const Vector vecAhead( g_DynaSideX[iSide] * DYNAMESH_SQUARE_SIZE, g_DynaSideY[iSide] * DYNAMESH_SQUARE_SIZE, 0 );
	const float flTall = m_Mover.m_flHeight;
	const float flBottom = BottomOf( vecFrom ) + 0.5f;

	// below what's already next to it
	const int iBeside = m_Squares[iSquare].m_iSide[iSide];
	const float flFrom = ( iBeside >= 0 ) ? MIN( vecFrom.z, BottomOf( m_Squares[iBeside].Pos() ) - flTall ) : vecFrom.z;

	bool bFound = false;
	for ( int i = 0; i < ARRAYSIZE( flAside ) && !bFound; i++ )
	{
		const Vector vecAside( fabsf( (float)g_DynaSideY[iSide] ) * flAside[i], fabsf( (float)g_DynaSideX[iSide] ) * flAside[i], 0 );
		const float flStep = i ? kDiveStep * 2.0f : kDiveStep;
		for ( float flZ = flFrom; flZ >= flBottom; )
		{
			Vector vecAt( vecFrom.x + vecAside.x, vecFrom.y + vecAside.y, flZ );
			trace_t tr;
			if ( !CanSwim( vecAt, vecAt + vecAhead ) )
			{
				if ( flZ == flBottom )
					break;
				flZ = MAX( flZ - flStep, flBottom );
				continue;
			}

			bFound = true;
			Fall( vecAt + vecAhead, flZ, flTall, tr );
			const int iThere = ( IsFloor( tr ) && IsReal( tr ) ) ? LandAt( tr.endpos, tr.plane.normal ) : -1;
			if ( iThere >= 0 && iThere != iBeside )
			{
				// not right at the top of the opening
				vecAt.z = MAX( MIN( m_Squares[iThere].m_flZ, flZ - kForAir * 4.0f ), flBottom );
				if ( !CanSwim( vecAt, vecAt + vecAhead ) )
					vecAt.z = flZ;
				NewHop( iSquare, iThere, DYNA_SWIM, Vector( vecAt.x, vecAt.y, vecFrom.z ), m_Squares[iThere].Pos(), vecAt.z );
			}
			flZ = BottomOf( Vector( vecAt.x, vecAt.y, flZ ) + vecAhead ) - flTall;
		}
	}
}

// Hole between two squares that a player falls through while both sides are fine. The midpoint is enough to rule most out.
bool CDynamesh::IsHole( const Vector &vecFrom, const Vector &vecTo, float flHeight, Vector *pMiddle )
{
	const float flTop = MAX( vecFrom.z, vecTo.z ) + m_Mover.m_flStep;
	const float flBottom = MIN( vecFrom.z, vecTo.z ) - m_Mover.m_flStep - 2.0f;
	const Vector vecMiddle = ( vecFrom + vecTo ) * 0.5f;

	trace_t tr;
	Ray_t ray;
	ray.Init( Vector( vecMiddle.x, vecMiddle.y, flTop ), Vector( vecMiddle.x, vecMiddle.y, flBottom ) );
	enginetrace->TraceRay( ray, MASK_PLAYERSOLID, &m_Filter, &tr );
	m_nTraces++;
	if ( tr.startsolid || tr.fraction < 1.0f )
		return false;

	const Vector vecAlong = vecTo - vecFrom;
	const int nParts = MAX( 2, (int)( vecAlong.Length2D() / kHoleStep ) );
	int nFirst = 0, nLast = 0;
	for ( int i = 1; i < nParts; i++ )
	{
		const Vector vecAt = vecFrom + vecAlong * ( (float)i / nParts );
		Sweep( Vector( vecAt.x, vecAt.y, flTop ), Vector( vecAt.x, vecAt.y, flBottom ), flHeight - m_Mover.m_flStep, tr );
		if ( !tr.startsolid && tr.fraction >= 1.0f )
		{
			if ( !pMiddle )
				return true;
			nFirst = nFirst ? nFirst : i;
			nLast = i;
		}
		else if ( nLast )
		{
			break;
		}
	}
	if ( !nLast )
		return false;
	*pMiddle = vecFrom + vecAlong * ( ( nFirst + nLast ) * 0.5f / nParts );
	return true;
}

// The mover is a bit thinner than a player. Fine for walking along walls, but here it would get stuck.
bool CDynamesh::FitsDown( const Vector &vecFrom, float flToZ )
{
	const float flHalf = m_Mover.m_flHalfWidth + 0.5f;
	const Vector vecTop = vecFrom + Vector( 0, 0, 1 );
	Ray_t ray;
	ray.Init( vecTop, Vector( vecTop.x, vecTop.y, MIN( flToZ + m_Mover.m_flStep, vecTop.z ) ), Vector( -flHalf, -flHalf, 0 ), Vector( flHalf, flHalf, m_Mover.m_flDuckHeight ) );
	trace_t tr;
	enginetrace->TraceRay( ray, MASK_PLAYERSOLID, &m_Filter, &tr );
	m_nTraces++;
	return !tr.startsolid && tr.fraction >= 1.0f;
}

bool CDynamesh::FitsDown( const Vector &vecFrom, float flToZ, Vector &vecMiddle, bool &bNarrow )
{
	const float flRoom = 6.0f;
	const bool bNarrowX = !FitsDown( vecFrom + Vector( flRoom, 0, 0 ), flToZ ) && !FitsDown( vecFrom - Vector( flRoom, 0, 0 ), flToZ );
	const bool bNarrowY = !FitsDown( vecFrom + Vector( 0, flRoom, 0 ), flToZ ) && !FitsDown( vecFrom - Vector( 0, flRoom, 0 ), flToZ );
	bNarrow = bNarrowX || bNarrowY;
	vecMiddle = vecFrom;
	if ( !bNarrow )
		return true;

	Vector vecSum = vec3_origin;
	int nFit = 0;
	for ( float flX = -flRoom; flX <= flRoom; flX += 1.0f )
	{
		for ( float flY = -flRoom; flY <= flRoom; flY += 1.0f )
		{
			const Vector vecAt = vecFrom + Vector( flX, flY, 0 );
			if ( FitsDown( vecAt, flToZ ) )
			{
				vecSum += vecAt;
				nFit++;
			}
		}
	}
	if ( !nFit )
		return false;
	vecMiddle = vecSum / nFit;
	return FitsDown( vecMiddle, flToZ );
}

// manholes and such, only the middle is open
void CDynamesh::TryHole( int iSquare, const Vector &vecHole )
{
	Vector vecMiddle = vecHole;
	bool bNarrow;
	trace_t tr;
	Fall( vecMiddle + Vector( 0, 0, m_Mover.m_flStep ), vecMiddle.z, m_Mover.m_flHeight - m_Mover.m_flStep, tr );
	if ( !IsFloor( tr ) || !IsReal( tr ) || vecMiddle.z - tr.endpos.z < kDitch || !FitsDown( vecHole, tr.endpos.z, vecMiddle, bNarrow ) )
		return;

	const int iThere = LandAt( tr.endpos, tr.plane.normal );
	const int iHop = NewHop( iSquare, iThere, DYNA_DROP, vecMiddle, tr.endpos, vecMiddle.z );
	if ( iHop >= 0 && m_Hops[iHop].m_vecTakeOff == vecMiddle )
		m_Hops[iHop].m_bHole = true;
}

// the hole can sit right where four squares meet
void CDynamesh::TryHoleAtCorner( int iSquare, int iSide )
{
	const DynaSquare_t &square = m_Squares[iSquare];
	const int iTurn = ( iSide + 1 ) & 3;
	const float flHalf = DYNAMESH_SQUARE_SIZE * 0.5f;
	const Vector vecCorner( MiddleOf( square.m_nX ) + ( g_DynaSideX[iSide] + g_DynaSideX[iTurn] ) * flHalf,
							MiddleOf( square.m_nY ) + ( g_DynaSideY[iSide] + g_DynaSideY[iTurn] ) * flHalf, square.m_flZ );
	Ray_t ray;
	ray.Init( vecCorner + Vector( 0, 0, m_Mover.m_flStep ), vecCorner - Vector( 0, 0, m_Mover.m_flStep + 2.0f ) );
	trace_t tr;
	enginetrace->TraceRay( ray, MASK_PLAYERSOLID, &m_Filter, &tr );
	m_nTraces++;
	if ( !tr.startsolid && tr.fraction >= 1.0f && !IsBlocked( square.Pos(), vecCorner, 1.0f ) )
		TryHole( iSquare, vecCorner );
}

// Walks like gamemovement does, steps and slopes included. vecPos ends up where it got.
DynaWalk_t CDynamesh::Walk( Vector &vecPos, float flX, float flY, float flHeight, DynaFloor_t &floor )
{
	const float flStep = m_Mover.m_flStep;
	const Vector vecStart = vecPos;
	trace_t tr;
	floor.m_bGood = false;

	// flat ground needs one try, steep ground one per step
	for ( int nGo = 0; nGo < 8; nGo++ )
	{
		Sweep( Vector( vecPos.x, vecPos.y, vecPos.z + flStep ), Vector( flX, flY, vecPos.z + flStep ), flHeight - flStep, tr );
		if ( tr.startsolid )
			return DYNA_WALK_WALL;

		const bool bThere = ( tr.fraction >= 1.0f );
		const Vector vecAt = tr.endpos;
		Fall( vecAt, vecPos.z, flHeight - flStep, tr );
		if ( tr.startsolid )
			return DYNA_WALK_WALL;
		if ( tr.fraction >= 1.0f || !IsReal( tr ) )
		{
			vecPos.x = vecAt.x;
			vecPos.y = vecAt.y;
			floor.m_bGood = false;
			return DYNA_WALK_EDGE;
		}
		if ( tr.plane.normal.z < kSteepest )
			return DYNA_WALK_WALL;

		const float flRise = tr.endpos.z - vecPos.z;
		if ( flRise > flStep + 1.0f )
		{
			vecPos = tr.endpos;
			floor.m_vecNormal = tr.plane.normal;
			return DYNA_WALK_UP;
		}

		if ( flRise > 1.0f && !Fits( tr.endpos + Vector( 0, 0, 0.1f ), flHeight ) )
			return DYNA_WALK_WALL;

		vecPos = tr.endpos;
		floor.m_vecNormal = tr.plane.normal;
		floor.m_bGood = true;
		if ( bThere )
		{
			// missing plank
			if ( nGo == 0 && fabsf( vecPos.z - vecStart.z ) <= flStep && IsHole( vecStart, vecPos, flHeight ) && !SwimsAt( vecStart ) && !SwimsAt( vecPos ) )
				return DYNA_WALK_HOLE;
			return DYNA_WALK_THERE;
		}
		if ( flRise < 0.5f )
			return DYNA_WALK_WALL;
	}
	return DYNA_WALK_WALL;
}

void CDynamesh::ExploreSide( int iSquare, int iSide )
{
	const DynaSquare_t &square = m_Squares[iSquare];
	const int nX = square.m_nX + g_DynaSideX[iSide];
	const int nY = square.m_nY + g_DynaSideY[iSide];
	if ( !InGrid( nX, nY ) )
		return;

	// the neighbour did this one already
	const int iKnown = square.m_iSide[iSide];
	if ( iKnown >= 0 )
	{
		// unless it only works in one direction, or a lift moved it
		const DynaSquare_t &known = m_Squares[iKnown];
		if ( ( known.m_nFlags & ( DYNA_SF_EXPLORED | DYNA_SF_QUEUED ) ) == DYNA_SF_EXPLORED && known.m_iSide[Dyna_Opposite( iSide )] == iSquare &&
			 fabsf( known.m_flZ - square.m_flZ ) <= DYNAMESH_SQUARE_SIZE + 8.0f )
			return;
		Part( iSquare, iSide );
	}

	const bool bCrouched = ( square.m_nFlags & DYNA_SF_CROUCH ) != 0;
	const bool bSwims = square.Swims();
	const float flTall = bCrouched ? m_Mover.m_flDuckHeight : m_Mover.m_flHeight;
	const Vector vecFrom = square.Pos();

	int iThere = FindInColumn( nX, nY, vecFrom.z, DYNAMESH_SQUARE_SIZE + 8.0f );
	const Vector2D vecTo( iThere >= 0 ? m_Squares[iThere].X() : MiddleOf( nX ), iThere >= 0 ? m_Squares[iThere].Y() : MiddleOf( nY ) );

	Vector vecAt = vecFrom;
	DynaFloor_t floor;
	DynaWalk_t nWalk = Walk( vecAt, vecTo.x, vecTo.y, flTall, floor );
	if ( nWalk == DYNA_WALK_THERE )
	{
		Arrive( iSquare, iSide, iThere, vecAt, floor, flTall );
		return;
	}
	if ( nWalk == DYNA_WALK_UP )
	{
		const int iUp = ( bSwims && ColumnOf( vecAt.x ) == nX && ColumnOf( vecAt.y ) == nY ) ? LandAt( vecAt, floor.m_vecNormal ) : -1;
		if ( iUp >= 0 )
		{
			NewHop( iSquare, iUp, DYNA_SWIM, vecFrom, m_Squares[iUp].Pos(), vecFrom.z );
			return;
		}
		vecAt = vecFrom;
		nWalk = DYNA_WALK_WALL;
	}
	if ( nWalk == DYNA_WALK_EDGE || nWalk == DYNA_WALK_HOLE )
	{
		m_nEdges |= ( 1 << iSide );
		if ( !bCrouched )
			TryLeap( iSquare, g_DynaSideX[iSide], g_DynaSideY[iSide], -FLT_MAX, ( nWalk == DYNA_WALK_HOLE ) ? 1 : 2 );
		Vector vecHole;
		if ( !bCrouched && nWalk == DYNA_WALK_HOLE && IsHole( vecFrom, vecAt, flTall, &vecHole ) )
			TryHole( iSquare, vecHole );
		return;
	}

	// far enough in to count as the next square
	const Vector vecWall = vecAt;
	const bool bGapAtWall = nWalk == DYNA_WALK_WALL && floor.m_bGood && vecFrom.z - vecAt.z >= kDitch;
	const bool bAtWall = floor.m_bGood && fabsf( vecAt.z - vecFrom.z ) <= m_Mover.m_flStep;
	const bool bSteep = !floor.m_bGood;
	const Vector vecAhead( g_DynaSideX[iSide], g_DynaSideY[iSide], 0 );
	if ( bAtWall && iThere < 0 )
	{
		const Vector vecBack = vecAt - vecAhead;
		if ( ColumnOf( vecBack.x ) == nX && ColumnOf( vecBack.y ) == nY )
		{
			Arrive( iSquare, iSide, iThere, vecBack, floor, flTall );
			return;
		}
	}

	// sidestep around the edge
	const bool bAlongX = ( g_DynaSideX[iSide] != 0 );
	const float flMine = bAlongX ? vecFrom.y : vecFrom.x;
	const float flMiddle = bAlongX ? MiddleOf( nY ) : MiddleOf( nX );
	float flAside[2] = { flMiddle - kSidestep, flMiddle + kSidestep };
	int nAside = 2;
	if ( iThere >= 0 )
	{
		flAside[0] = bAlongX ? vecTo.y : vecTo.x;
		nAside = 1;
	}
	for ( int i = 0; i < nAside; i++ )
	{
		if ( fabsf( flAside[i] - flMine ) < 1.0f )
			continue;

		Vector vecTry = vecFrom;
		DynaFloor_t aside;
		if ( Walk( vecTry, bAlongX ? vecFrom.x : flAside[i], bAlongX ? flAside[i] : vecFrom.y, flTall, aside ) != DYNA_WALK_THERE )
			continue;
		if ( fabsf( vecTry.z - vecFrom.z ) > m_Mover.m_flStep )
			continue;

		DynaWalk_t nTry = Walk( vecTry, bAlongX ? vecTo.x : flAside[i], bAlongX ? flAside[i] : vecTo.y, flTall, aside );
		if ( nTry == DYNA_WALK_WALL && iThere < 0 && aside.m_bGood && fabsf( vecTry.z - vecFrom.z ) <= m_Mover.m_flStep )
		{
			vecTry -= vecAhead;
			if ( ColumnOf( vecTry.x ) == nX && ColumnOf( vecTry.y ) == nY )
				nTry = DYNA_WALK_THERE;
		}
		if ( nTry == DYNA_WALK_THERE )
		{
			Arrive( iSquare, iSide, iThere, vecTry, aside, flTall );
			return;
		}
	}

	if ( bCrouched )
	{
		if ( IsNearDoor( vecFrom ) )
			TryDoor( iSquare, iSide, true );
		return;
	}

	// door, or a gap that's off the grid (half open doors)
	if ( ( iThere >= 0 || IsNearDoor( vecFrom ) ) && TryDoor( iSquare, iSide ) )
		return;

	if ( bSwims )
	{
		TrySwimOut( iSquare, iSide, bAtWall ? vecWall : vecFrom );
		return;
	}

	// crouch
	vecAt = vecFrom;
	if ( Walk( vecAt, vecTo.x, vecTo.y, m_Mover.m_flDuckHeight, floor ) == DYNA_WALK_THERE )
	{
		Arrive( iSquare, iSide, iThere, vecAt, floor, m_Mover.m_flDuckHeight );
		return;
	}
	if ( IsNearDoor( vecFrom ) && TryDoor( iSquare, iSide, true ) )
		return;

	// jump over or drop down
	if ( bAtWall )
	{
		TryJump( iSquare, iSide, vecWall );
	}
	else
	{
		TrySlide( iSquare, iSide );

		// gap in front of a wall
		Vector vecGap;
		if ( bGapAtWall && IsHole( vecFrom, Vector( vecWall.x, vecWall.y, vecFrom.z ), flTall, &vecGap ) )
			TryHole( iSquare, vecGap );

		// too steep, maybe there's a ledge behind it
		if ( bSteep )
			TryJump( iSquare, iSide, vecFrom );
	}
}

// iThere: the square it already is, or -1
void CDynamesh::Arrive( int iSquare, int iSide, int iThere, const Vector &vecAt, const DynaFloor_t &floor, float flHeight )
{
	const Vector vecFrom = m_Squares[iSquare].Pos();
	const int nX = m_Squares[iSquare].m_nX + g_DynaSideX[iSide];
	const int nY = m_Squares[iSquare].m_nY + g_DynaSideY[iSide];

	if ( iThere < 0 || fabsf( m_Squares[iThere].m_flZ - vecAt.z ) > 12.0f )
	{
		iThere = FindInColumn( nX, nY, vecAt.z, 12.0f );
		if ( iThere < 0 )
		{
			Vector vecOn = vecAt;
			DynaFloor_t on = floor;
			if ( !SwimsAt( vecAt ) && StepOnto( vecOn, on.m_vecNormal, kDitch, true ) )
				iThere = FindInColumn( nX, nY, vecOn.z, 12.0f );
			if ( iThere < 0 )
			{
				const bool bCrouch = !Fits( vecOn + Vector( 0, 0, 0.1f ), m_Mover.m_flHeight );
				iThere = NewSquare( vecOn, on, bCrouch );
				if ( iThere < 0 )
					return;
				Queue( iThere, m_bUrgent );
			}
		}
	}

	// stairs and slopes work both ways, ledges don't
	if ( vecFrom.z - vecAt.z > m_Mover.m_flStep )
	{
		Vector vecBack = m_Squares[iThere].Pos();
		DynaFloor_t back;
		const bool bBack = ( Walk( vecBack, vecFrom.x, vecFrom.y, flHeight, back ) == DYNA_WALK_THERE && fabsf( vecBack.z - vecFrom.z ) < 4.0f );
		if ( !bBack )
		{
			// TryDive does that
			if ( m_Squares[iSquare].Swims() && m_Squares[iThere].Swims() )
				return;

			Vector vecMiddle;
			bool bNarrow;
			if ( !FitsDown( Vector( vecAt.x, vecAt.y, vecFrom.z ), vecAt.z, vecMiddle, bNarrow ) )
				return;

			// right onto it, not onto its rim
			trace_t tr;
			if ( !m_Squares[iThere].Swims() && !Underfoot( m_Squares[iThere].Pos(), m_Mover.m_flStep, tr ) )
			{
				const int iBetter = LandAt( vecAt, floor.m_vecNormal );
				if ( iBetter >= 0 && iBetter != iSquare )
					iThere = iBetter;
			}
			const Vector vecEdge = bNarrow ? vecMiddle : vecFrom + Vector( g_DynaSideX[iSide], g_DynaSideY[iSide], 0 ) * ( DYNAMESH_SQUARE_SIZE * 0.5f );
			const int iHop = NewHop( iSquare, iThere, DYNA_DROP, vecEdge, m_Squares[iThere].Pos(), vecFrom.z );
			if ( bNarrow && iHop >= 0 && m_Hops[iHop].m_vecTakeOff == vecEdge )
				m_Hops[iHop].m_bHole = true;
			if ( vecFrom.z - vecAt.z > kDitch && !( m_Squares[iSquare].m_nFlags & DYNA_SF_CROUCH ) )
			{
				m_nEdges |= ( 1 << iSide );
				TryLeap( iSquare, g_DynaSideX[iSide], g_DynaSideY[iSide], vecAt.z );
			}
			return;
		}
	}

	// half open door or a pipe in between
	const bool bLow = flHeight < m_Mover.m_flHeight && !( ( m_Squares[iSquare].m_nFlags | m_Squares[iThere].m_nFlags ) & DYNA_SF_CROUCH );
	Join( iSquare, iThere, iSide, bLow );
}

// makes one if there's none
int CDynamesh::LandAt( const Vector &vecWhere, const Vector &vecNormal )
{
	Vector vecAt = vecWhere, vecUpwards = vecNormal;
	const bool bFloats = FloatsAt( vecWhere, vecAt.z );
	const bool bGood = !bFloats && StepOnto( vecAt, vecUpwards, kBeside, false );
	int iThere = FindInColumn( ColumnOf( vecAt.x ), ColumnOf( vecAt.y ), vecAt.z, 12.0f );
	if ( iThere >= 0 )
	{
		trace_t tr;
		if ( bGood && !m_Squares[iThere].Swims() && !( m_Squares[iThere].m_nLow & DYNA_LOW_MOVED ) && !Underfoot( m_Squares[iThere].Pos(), m_Mover.m_flStep, tr ) )
			MoveSquare( iThere, vecAt, vecUpwards );
		return iThere;
	}

	const Vector vecUp( 0, 0, 0.1f );
	const bool bCrouch = !Fits( vecAt + vecUp, m_Mover.m_flHeight );
	if ( bCrouch && !Fits( vecAt + vecUp, m_Mover.m_flDuckHeight ) )
		return -1;

	DynaFloor_t floor;
	floor.m_vecNormal = bFloats ? Vector( 0, 0, 1 ) : vecUpwards;
	floor.m_bGood = true;
	iThere = NewSquare( vecAt, floor, bCrouch );
	if ( iThere >= 0 )
		Queue( iThere, m_bUrgent );
	return iThere;
}

// Blocked at jump height, but maybe there's a gap lower down (boards over a doorway). Lowers vecUp to the best height.
float CDynamesh::FindWindow( Vector &vecUp, const Vector &vecAhead, float flFloor, float flFar )
{
	static const float kLower = 4.0f;
	static const float kThrough = 34.0f;

	trace_t tr;
	Sweep( vecUp - Vector( 0, 0, 0.5f ), vecUp - Vector( 0, 0, 0.5f ) + vecAhead * kFoothold, 1.0f, tr );
	if ( tr.startsolid || tr.fraction < 1.0f )
		return 0.0f;

	float flMost = 0.0f;
	const Vector vecHighest = vecUp;
	for ( float flDown = kLower; vecHighest.z - flDown > flFloor + m_Mover.m_flStep + 1.0f && flMost < kThrough; flDown += kLower )
	{
		const Vector vecTry = vecHighest - Vector( 0, 0, flDown );
		Sweep( vecTry, vecTry + vecAhead * flFar, m_Mover.m_flDuckHeight, tr );
		if ( tr.startsolid || tr.fraction * flFar <= flMost )
			continue;
		flMost = tr.fraction * flFar;
		vecUp = vecTry;
	}
	return flMost;
}

// Crouch jump over whatever is at vecWall.
void CDynamesh::TryJump( int iSquare, int iSide, const Vector &vecWall )
{
	const float flJump = m_Mover.m_flJump - 1.0f;
	const bool bAlongX = ( g_DynaSideX[iSide] != 0 );
	const float flSign = bAlongX ? g_DynaSideX[iSide] : g_DynaSideY[iSide];
	const Vector vecAhead( g_DynaSideX[iSide], g_DynaSideY[iSide], 0 );
	trace_t tr;

	Vector vecUp = vecWall + Vector( 0, 0, 0.1f );
	Sweep( vecUp, vecUp + Vector( 0, 0, flJump ), m_Mover.m_flHeight, tr );
	if ( tr.startsolid )
		return;
	if ( flJump * tr.fraction < kHeadroom )
		return;
	const float flHighest = flJump * tr.fraction + m_Mover.m_flDuckLift - 1.0f;
	if ( flHighest <= m_Mover.m_flStep + 1.0f )
		return;
	vecUp.z = vecWall.z + flHighest;

	// mostly walls, stop here
	const float flFar = DYNAMESH_SQUARE_SIZE * 3.0f;
	Sweep( vecUp, vecUp + vecAhead * flFar, m_Mover.m_flDuckHeight, tr );
	if ( tr.startsolid )
		return;
	float flClear = tr.fraction * flFar;
	if ( flClear < kFoothold )
		flClear = FindWindow( vecUp, vecAhead, vecWall.z, flFar );
	if ( flClear < kFoothold )
		return;

	const Vector vecOver = vecUp + vecAhead * MIN( flClear, 16.0f );
	Sweep( vecOver, Vector( vecOver.x, vecOver.y, vecWall.z ), m_Mover.m_flDuckHeight, tr );
	if ( tr.startsolid || tr.fraction >= 1.0f )
		return;
	const float flTop = tr.endpos.z - vecWall.z;
	if ( flTop <= m_Mover.m_flStep )
		return;
	const DynaWay_t nWay = ( flTop < flJump - 1.0f ) ? DYNA_JUMP : DYNA_DUCKJUMP;
	Vector vecTop = tr.endpos;
	bool bTopGood = ( tr.plane.normal.z >= kSteepest && IsReal( tr ) );
	Vector vecTopNormal = tr.plane.normal;

	bool bOnTop = false, bLanded = false;
	for ( int n = 1; n <= 4; n++ )
	{
		Vector vecDown = vecUp;
		float &flAlong = bAlongX ? vecDown.x : vecDown.y;
		const int nColumn = ColumnOf( bAlongX ? m_Squares[iSquare].X() : m_Squares[iSquare].Y() ) + n * (int)flSign;
		if ( nColumn < 0 || nColumn >= DYNA_GRID_SIDE )
			break;
		flAlong = MiddleOf( nColumn );

		const float flAway = ( flAlong - ( bAlongX ? vecWall.x : vecWall.y ) ) * flSign;
		if ( flAway < kFoothold )
			continue;
		if ( flAway > flClear )
			break;

		Fall( vecDown, vecWall.z, m_Mover.m_flDuckHeight, tr );
		if ( tr.startsolid || tr.fraction >= 1.0f )
			break;
		if ( tr.plane.normal.z < kSteepest || !IsReal( tr ) )
			continue;

		const float flHeight = tr.endpos.z - vecWall.z;
		const bool bTop = ( flHeight > m_Mover.m_flStep );
		if ( bTop && bOnTop )
			continue;

		const int iLand = LandAt( tr.endpos, tr.plane.normal );
		if ( iLand >= 0 && ( !bTop || ( m_Squares[iLand].Pos() - vecWall ).Length2D() < kPushOff ) )
			NewHop( iSquare, iLand, nWay, vecWall, m_Squares[iLand].Pos(), vecWall.z + flTop );
		bLanded = true;
		if ( !bTop )
			break;
		bOnTop = true;
	}

	// narrow things, and things that start steep like a bent fence
	for ( float flAway = 16.0f + kHoleStep; !bLanded && !bTopGood && flAway <= flClear - 1.0f; flAway += kHoleStep )
	{
		const Vector vecFeel = vecUp + vecAhead * flAway;
		Sweep( vecFeel, Vector( vecFeel.x, vecFeel.y, vecWall.z ), m_Mover.m_flDuckHeight, tr );
		if ( tr.startsolid || tr.fraction >= 1.0f || tr.endpos.z - vecWall.z <= m_Mover.m_flStep )
			break;
		vecTop = tr.endpos;
		vecTopNormal = tr.plane.normal;
		bTopGood = ( vecTopNormal.z >= kSteepest && IsReal( tr ) );
	}
	if ( !bLanded && bTopGood )
	{
		const int iLand = LandAt( vecTop, vecTopNormal );
		if ( iLand >= 0 && ( m_Squares[iLand].Pos() - vecWall ).Length2D() < kPushOff )
			NewHop( iSquare, iLand, ( vecTop.z - vecWall.z < flJump - 1.0f ) ? DYNA_JUMP : DYNA_DUCKJUMP, vecWall, m_Squares[iLand].Pos(), MAX( vecTop.z, vecWall.z + flTop ) );
	}
}

// too steep to stand, so it slides down to where it can
void CDynamesh::TrySlide( int iSquare, int iSide )
{
	const Vector vecFrom = m_Squares[iSquare].Pos();
	const Vector vecAhead( g_DynaSideX[iSide] * DYNAMESH_SQUARE_SIZE, g_DynaSideY[iSide] * DYNAMESH_SQUARE_SIZE, 0 );
	const Vector vecUp( 0, 0, m_Mover.m_flStep );
	const float flTall = m_Mover.m_flHeight;

	trace_t tr;
	Sweep( vecFrom + vecUp, vecFrom + vecUp + vecAhead, flTall - m_Mover.m_flStep, tr );
	if ( tr.startsolid || tr.fraction < 1.0f )
		return;
	Fall( tr.endpos, vecFrom.z, flTall - m_Mover.m_flStep, tr );
	if ( tr.startsolid || tr.fraction >= 1.0f || tr.plane.normal.z >= kSteepest || tr.endpos.z > vecFrom.z - 2.0f )
		return;

	float flFall = vecFrom.z - tr.endpos.z;
	for ( int nGo = 0; nGo < kMostSlides; nGo++ )
	{
		const Vector vecNormal = tr.plane.normal;
		const Vector vecAt = tr.endpos;
		if ( vecNormal.z >= kSteepest )
		{
			const int iLand = IsReal( tr ) ? LandAt( vecAt, vecNormal ) : -1;
			if ( iLand >= 0 )
				NewHop( iSquare, iLand, DYNA_DROP, vecFrom + vecAhead * 0.5f, m_Squares[iLand].Pos(), vecFrom.z );
			return;
		}
		if ( vecNormal.z < 0.05f )
			return;

		Vector vecDown( vecNormal.x * vecNormal.z, vecNormal.y * vecNormal.z, vecNormal.z * vecNormal.z - 1.0f );
		VectorNormalize( vecDown );
		const Vector vecStart = vecAt + vecNormal * 0.25f;
		Sweep( vecStart, vecStart + vecDown * kSlide, flTall, tr );
		if ( tr.startsolid )
			return;
		if ( tr.fraction >= 1.0f )
		{
			Fall( tr.endpos, tr.endpos.z, flTall, tr );
			if ( tr.startsolid || tr.fraction >= 1.0f )
				return;
		}

		flFall += ( vecAt.z - tr.endpos.z ) * ( 1.0f - vecNormal.z * vecNormal.z );
		if ( flFall > m_Mover.m_flMostDrop )
			return;
	}
}

// Would it get through with the doors open? Leads to the first free spot behind them. bLow = crouched.
bool CDynamesh::TryDoor( int iSquare, int iSide, bool bLow )
{
	const DynaSquare_t &square = m_Squares[iSquare];
	const float flTall = bLow ? m_Mover.m_flDuckHeight : m_Mover.m_flHeight;
	const Vector vecFrom = square.Pos();
	const bool bAlongX = ( g_DynaSideX[iSide] != 0 );
	const float flMine = bAlongX ? vecFrom.y : vecFrom.x;
	const float flMiddle = bAlongX ? MiddleOf( square.m_nY ) : MiddleOf( square.m_nX );
	const float flLine[3] = { flMine, flMiddle - kSidestep, flMiddle + kSidestep };

	for ( int i = 0; i < ARRAYSIZE( flLine ); i++ )
	{
		Vector vecAt = vecFrom;
		DynaFloor_t floor;
		if ( i > 0 )
		{
			if ( fabsf( flLine[i] - flMine ) < 1.0f )
				continue;
			if ( Walk( vecAt, bAlongX ? vecFrom.x : flLine[i], bAlongX ? flLine[i] : vecFrom.y, flTall, floor ) != DYNA_WALK_THERE )
				continue;
		}

		const Vector vecStart = vecAt;
		for ( int n = 1; n <= kDoorDepth; n++ )
		{
			const int nX = square.m_nX + g_DynaSideX[iSide] * n;
			const int nY = square.m_nY + g_DynaSideY[iSide] * n;
			if ( !InGrid( nX, nY ) )
				break;

			m_Filter.m_bDoorsOpen = true;
			const DynaWalk_t nWalk = Walk( vecAt, bAlongX ? MiddleOf( nX ) : flLine[i], bAlongX ? flLine[i] : MiddleOf( nY ), flTall, floor );
			m_Filter.m_bDoorsOpen = false;
			if ( nWalk != DYNA_WALK_THERE )
				break;
			if ( !Fits( vecAt + Vector( 0, 0, 0.1f ), flTall ) )
				continue;

			const int iThere = LandAt( vecAt, floor.m_vecNormal );
			return iThere < 0 || iThere == iSquare || NewWayThrough( iSquare, iThere, vecStart, vecAt, flTall );
		}
	}
	return false;
}

bool CDynamesh::NewWayThrough( int iFrom, int iTo, const Vector &vecFrom, const Vector &vecTo, float flHeight )
{
	if ( m_Squares[iFrom].Swims() && m_Squares[iTo].Swims() && !DoorBetween( vecFrom, vecTo ) )
	{
		if ( CanSwim( vecFrom, Vector( vecTo.x, vecTo.y, vecFrom.z ) ) )
			NewHop( iFrom, iTo, DYNA_SWIM, vecFrom, m_Squares[iTo].Pos(), vecFrom.z );
		return true;
	}

	const int iHop = NewHop( iFrom, iTo, DYNA_DOOR, vecFrom, vecTo, vecFrom.z );
	if ( iHop < 0 )
		return true;

	const Vector vecUp( 0, 0, m_Mover.m_flStep );
	trace_t tr;
	Sweep( vecFrom + vecUp, vecTo + vecUp, flHeight - m_Mover.m_flStep, tr );
	if ( ( tr.startsolid || tr.fraction < 1.0f ) && IsLoose( tr.m_pEnt ) )
		m_Hops[iHop].m_bLoose = true;
	return !m_Hops[iHop].m_bLoose;
}

// doorways at an angle to the grid
void CDynamesh::TryCorner( int iSquare, int iSide )
{
	const DynaSquare_t &square = m_Squares[iSquare];
	const int iTurn = ( iSide + 1 ) & 3;
	const Vector vecFrom = square.Pos();
	Vector vecAt = vecFrom;
	for ( int n = 1; n <= kDoorDepth; n++ )
	{
		const int nX = square.m_nX + ( g_DynaSideX[iSide] + g_DynaSideX[iTurn] ) * n;
		const int nY = square.m_nY + ( g_DynaSideY[iSide] + g_DynaSideY[iTurn] ) * n;
		if ( !InGrid( nX, nY ) )
			return;

		DynaFloor_t floor;
		m_Filter.m_bDoorsOpen = true;
		const DynaWalk_t nWalk = Walk( vecAt, MiddleOf( nX ), MiddleOf( nY ), m_Mover.m_flHeight, floor );
		m_Filter.m_bDoorsOpen = false;
		if ( nWalk != DYNA_WALK_THERE )
			return;
		if ( !Fits( vecAt + Vector( 0, 0, 0.1f ), m_Mover.m_flHeight ) )
			continue;

		const int iThere = LandAt( vecAt, floor.m_vecNormal );
		if ( iThere >= 0 && iThere != iSquare )
			NewWayThrough( iSquare, iThere, vecFrom, vecAt, m_Mover.m_flHeight );
		return;
	}
}

CBaseEntity *CDynamesh::DoorBetween( const Vector &vecFrom, const Vector &vecTo )
{
	const Vector vecUp( 0, 0, m_Mover.m_flStep );
	trace_t tr;
	Sweep( vecFrom + vecUp, vecTo + vecUp, m_Mover.m_flHeight - m_Mover.m_flStep, tr );
	if ( ( !tr.startsolid && tr.fraction >= 1.0f ) || !tr.m_pEnt || tr.m_pEnt->IsWorld() )
		return NULL;
	return m_pHost->CanOpen( tr.m_pEnt ) ? tr.m_pEnt : NULL;
}

// can't get back out if it falls in
bool CDynamesh::IsOverGap( const Vector &vecFrom, const Vector &vecTo, float flOverZ )
{
	Vector vecAlong = vecTo - vecFrom;
	vecAlong.z = 0.0f;
	const float flFar = VectorNormalize( vecAlong );
	const float flTop = MAX( flOverZ, MAX( vecFrom.z, vecTo.z ) ) + 1.0f;
	const float flDeep = MIN( vecFrom.z, vecTo.z ) - m_Mover.m_flJump - m_Mover.m_flDuckLift;
	int nClear = 0;
	for ( float flAt = 12.0f; flAt < flFar - 8.0f && nClear < 2; flAt += 14.0f )
	{
		const Vector vecAt = vecFrom + vecAlong * flAt;
		trace_t tr;
		UTIL_TraceLine( Vector( vecAt.x, vecAt.y, flTop ), Vector( vecAt.x, vecAt.y, flDeep ), MASK_PLAYERSOLID, &m_Filter, &tr );
		m_nTraces++;
		nClear = ( !tr.startsolid && tr.fraction >= 1.0f ) ? nClear + 1 : 0;
	}
	return nClear >= 2;
}

// Gap jump. nFirst: minimum distance in squares.
void CDynamesh::TryLeap( int iSquare, int nStepX, int nStepY, float flBelow, int nFirst )
{
	const Vector vecFrom = m_Squares[iSquare].Pos();
	const float flStep = DYNAMESH_SQUARE_SIZE * sqrtf( (float)( nStepX * nStepX + nStepY * nStepY ) );
	const Vector vecAhead( nStepX * DYNAMESH_SQUARE_SIZE / flStep, nStepY * DYNAMESH_SQUARE_SIZE / flStep, 0 );
	const float flRise = m_Mover.m_flStep;

	const float flMostSpeed = m_Mover.m_flFastest * kLeapSpeed;
	const int nMost = (int)( FurthestLeap() / flStep );
	if ( nMost < nFirst || m_Squares[iSquare].Swims() )
		return;

	trace_t tr;
	const Vector vecUp = vecFrom + Vector( 0, 0, flRise );
	Sweep( vecUp, vecUp + vecAhead * ( nMost * flStep ), m_Mover.m_flHeight, tr );
	if ( tr.startsolid )
		return;
	const float flClear = tr.fraction * nMost * flStep;

	// standing at the very edge
	float flOff = kLeapOff;
	for ( float flTry = kLeapOff + 6.0f; flTry <= kLeapOut && flTry < flClear; flTry += 6.0f )
	{
		const Vector vecEdge = vecUp + vecAhead * flTry;
		Sweep( vecEdge, vecEdge - Vector( 0, 0, flRise + 4.0f ), m_Mover.m_flHeight, tr );
		if ( tr.startsolid || !IsFloor( tr ) )
			break;
		flOff = flTry;
	}

	for ( int nHalf = MAX( 2, nFirst * 2 - 1 ); nHalf <= nMost * 2; nHalf++ )
	{
		const float flAway = nHalf * flStep * 0.5f;
		if ( flAway > flClear )
			break;

		const Vector vecDown = vecUp + vecAhead * flAway;
		Sweep( vecDown, vecDown - Vector( 0, 0, flRise + kLeapDown ), m_Mover.m_flHeight, tr );
		if ( tr.startsolid )
			break;
		if ( !IsFloor( tr ) || tr.endpos.z < flBelow + kDitch || !IsReal( tr ) )
			continue;
		if ( SpeedToLeap( flAway - flOff, vecFrom.z - tr.endpos.z, true ) > flMostSpeed )
			continue;

		Vector vecLand = tr.endpos, vecNormal = tr.plane.normal;
		StepOnto( vecLand, vecNormal, kBeside, false );
		const float flFurther = ( vecLand - tr.endpos ).Length2D();
		const int iLand = LandAt( vecLand, vecNormal );
		if ( iLand >= 0 && iLand != iSquare )
		{
			const float flFar = ( m_Squares[iLand].Pos().AsVector2D() - vecFrom.AsVector2D() ).Length() - flFurther;
			const float flNeeds = SpeedToLeap( flFar - flOff, vecFrom.z - m_Squares[iLand].m_flZ, true );
			if ( flNeeds > flMostSpeed * kLeapMore )
				continue;
			const int iHop = NewHop( iSquare, iLand, DYNA_JUMP, vecFrom + vecAhead * flOff, m_Squares[iLand].Pos(), vecFrom.z );
			if ( iHop >= 0 )
				m_Hops[iHop].m_flNeeds = MAX( m_Hops[iHop].m_flNeeds, flNeeds );
		}
		break;
	}
}

// lower landings reach further
float CDynamesh::FurthestLeap( void ) const
{
	return m_Mover.m_flFastest * kLeapSpeed / MAX( 0.1f, SpeedToLeap( 1.0f, kLeapDown, true ) ) + kLeapOff;
}

// NULL = has to work for everyone
bool CDynamesh::CanTake( const DynaHop_t &hop, const DynaRider_t *pRider ) const
{
	if ( hop.m_nOwner && ( !pRider || pRider->m_iPlayer != hop.m_nOwner ) )
		return false;
	const float flSpeed = ( pRider && pRider->m_flSpeed > 0.0f ) ? pRider->m_flSpeed : m_Mover.m_flSpeed;
	return hop.m_flNeeds <= flSpeed * kLeapSpeed * kLeapMore;
}

// fits, but not standing up
bool CDynamesh::IsLowTowards( const Vector &vecFrom, const Vector &vecTo )
{
	Vector vecAlong = vecTo - vecFrom;
	vecAlong.z = 0.0f;
	const float flFar = MIN( VectorNormalize( vecAlong ), DYNAMESH_SQUARE_SIZE );
	const Vector vecUp = vecFrom + Vector( 0, 0, 1 );
	trace_t tr;
	Sweep( vecUp, vecUp + vecAlong * flFar, m_Mover.m_flHeight, tr );
	return tr.startsolid || tr.fraction < 1.0f;
}

// pOnto: entity it lands on, if any
bool CDynamesh::FindLanding( const Vector &vecPos, CBaseEntity *&pOnto )
{
	const Vector vecStep( 0, 0, m_Mover.m_flStep );
	trace_t tr;
	Sweep( vecPos + vecStep, vecPos - vecStep, m_Mover.m_flDuckHeight - m_Mover.m_flStep, tr );
	pOnto = ( tr.m_pEnt && !tr.m_pEnt->IsWorld() ) ? tr.m_pEnt : NULL;
	return IsFloor( tr ) || SwimsAt( vecPos );
}

bool CDynamesh::IsDeathBelow( const Vector &vecFrom, const Vector &vecTo )
{
	const Vector vecBody( m_Mover.m_flHalfWidth, m_Mover.m_flHalfWidth, 0 );
	const float flLow = MIN( vecFrom.z, vecTo.z );
	for ( int i = 1; i <= 3; i++ )
	{
		Vector vecAt = vecFrom + ( vecTo - vecFrom ) * ( i * 0.25f );
		vecAt.z = MAX( vecFrom.z, vecTo.z ) + m_Mover.m_flStep;
		Vector vecBottom = vecAt;
		vecBottom.z = flLow - m_Mover.m_flMostDrop;

		trace_t tr;
		Sweep( vecAt, vecBottom, m_Mover.m_flDuckHeight, tr );
		if ( tr.startsolid )
			continue;
		if ( tr.fraction >= 1.0f && !( UTIL_PointContents( tr.endpos ) & MASK_WATER ) )
			return true;
		if ( tr.endpos.z < flLow - kDitch )
		{
			vecAt.z = flLow - kDitch + m_Mover.m_flHeight;
			if ( HurtIn( tr.endpos - vecBody, vecAt + vecBody ) & DYNA_SF_DEADLY )
				return true;
		}
	}
	return false;
}

static float Dyna_FallHurts( CBasePlayer *pBot, float flGravity, float flDown )
{
	const float flSpeed = sqrtf( 2.0f * flGravity * MAX( 0.0f, flDown + 8.0f ) );
	if ( flSpeed <= PLAYER_MAX_SAFE_FALL_SPEED )
		return 0.0f;
	const float flWas = pBot->m_Local.m_flFallVelocity;
	pBot->m_Local.m_flFallVelocity = flSpeed;
	const float flHurts = g_pGameRules->FlPlayerFallDamage( pBot );
	pBot->m_Local.m_flFallVelocity = flWas;
	return flHurts;
}

// Only reached when there's no normal way. Least damage wins, distance breaks ties.
bool CDynamesh::FindFall( CBasePlayer *pBot, const Vector &vecGoal, float flMostHurt, DynaFall_t &fall )
{
	const Vector vecFeet = pBot->GetAbsOrigin();
	const int iGoal = NearestSquare( vecGoal, 128.0f );
	CUtlVector< bool > here, there;
	if ( flMostHurt <= 0.0f || iGoal < 0 || !SpreadOut( vecFeet, false, here ) || here[iGoal] || !SpreadOut( vecGoal, true, there ) )
		return false;

	float flDeepest = m_Mover.m_flMostDrop;
	while ( flDeepest < kDeepest && Dyna_FallHurts( pBot, m_Mover.m_flGravity, flDeepest + kStep ) <= flMostHurt )
		flDeepest += kStep;

	const Vector vecStep( 0, 0, m_Mover.m_flStep );
	const Vector vecBody( m_Mover.m_flHalfWidth, m_Mover.m_flHalfWidth, 0 );
	float flBest = FLT_MAX;
	for ( int iSquare = 0; iSquare < here.Count(); iSquare++ )
	{
		const DynaSquare_t &square = m_Squares[iSquare];
		if ( !here[iSquare] || !square.IsAlive() || square.Swims() || ( square.m_nFlags & ( DYNA_SF_CROUCH | DYNA_SF_HURT | DYNA_SF_WATER ) ) )
			continue;
		const Vector vecFrom = square.Pos();
		const float flFar = vecFrom.DistTo( vecFeet );
		if ( flFar > kFallRange )
			continue;

		for ( int iSide = 0; iSide < DYNA_SIDES; iSide++ )
		{
			if ( square.m_iSide[iSide] >= 0 )
				continue;

			// or over a railing
			const Vector vecAhead = Vector( g_DynaSideX[iSide], g_DynaSideY[iSide], 0 ) * kFallOut;
			Vector vecUp = vecStep;
			float flTall = m_Mover.m_flHeight - m_Mover.m_flStep;
			trace_t tr;
			Sweep( vecFrom + vecUp, vecFrom + vecUp + vecAhead, flTall, tr );
			if ( tr.startsolid )
				continue;
			const bool bJump = ( tr.fraction < 1.0f );
			if ( bJump )
			{
				vecUp.z = m_Mover.m_flJump + m_Mover.m_flDuckLift - 2.0f;
				flTall = m_Mover.m_flDuckHeight;
				Sweep( vecFrom + vecStep, vecFrom + vecUp, flTall, tr );
				if ( tr.startsolid || tr.fraction < 1.0f )
					continue;
				Sweep( vecFrom + vecUp, vecFrom + vecUp + vecAhead, flTall, tr );
				if ( tr.startsolid || tr.fraction < 1.0f )
					continue;
			}

			const Vector vecOver = vecFrom + vecUp + vecAhead;
			Sweep( vecOver, Vector( vecOver.x, vecOver.y, vecFrom.z - flDeepest ), flTall, tr );
			Vector vecLand = tr.endpos;
			if ( tr.startsolid || tr.fraction >= 1.0f || !IsFloor( tr ) || !IsReal( tr ) )
				continue;
			FloatsAt( tr.endpos, vecLand.z );
			if ( vecFrom.z - vecLand.z < kDitch )
				continue;
			int iLand = FindInColumn( ColumnOf( vecLand.x ), ColumnOf( vecLand.y ), vecLand.z, 12.0f );
			if ( iLand < 0 )
				iLand = NearestSquare( vecLand, DYNAMESH_SQUARE_SIZE * 2.0f, 24.0f, 24.0f );
			if ( iLand < 0 || iLand >= there.Count() || !there[iLand] || ( HurtIn( vecLand - vecBody, vecOver + vecBody ) & DYNA_SF_DEADLY ) )
				continue;

			// keep some distance to anything worse
			Sweep( vecOver, vecOver + vecAhead, flTall, tr );
			const Vector vecFurther = tr.endpos;
			Sweep( vecFurther, Vector( vecFurther.x, vecFurther.y, vecLand.z - kFallSpread ), flTall, tr );
			if ( tr.startsolid || tr.fraction >= 1.0f || ( HurtIn( tr.endpos - vecBody, vecFurther + vecBody ) & DYNA_SF_DEADLY ) )
				continue;

			const bool bWater = ( enginetrace->GetPointContents( vecLand + Vector( 0, 0, 12 ) ) & CONTENTS_WATER ) != 0;
			const float flHurts = bWater ? 0.0f : Dyna_FallHurts( pBot, m_Mover.m_flGravity, vecFrom.z - vecLand.z + ( bJump ? m_Mover.m_flJump : 0.0f ) );
			const float flWorth = flHurts + flFar * 0.002f + ( bJump ? 0.5f : 0.0f );
			if ( flHurts > flMostHurt || flWorth >= flBest )
				continue;
			flBest = flWorth;
			fall.m_vecEdge = vecFrom;
			fall.m_vecOut = vecFrom + vecAhead * 2.0f;
			fall.m_vecLand = vecLand;
			fall.m_flHurts = flHurts;
			fall.m_bJump = bJump;
		}
	}
	return flBest < FLT_MAX;
}

// how far there's floor to that side
float CDynamesh::RoomTowards( const Vector &vecFrom, const Vector &vecSide )
{
	const float flStep = m_Mover.m_flStep;
	float flZ = vecFrom.z, flRoom = 0.0f;
	for ( float flFar = kHoleStep; flFar <= kRoomAround; flFar += kHoleStep )
	{
		const Vector vecAt( vecFrom.x + vecSide.x * flFar, vecFrom.y + vecSide.y * flFar, flZ + flStep );
		trace_t tr;
		Sweep( vecAt, vecAt - Vector( 0, 0, 2.0f * flStep ), m_Mover.m_flDuckHeight - flStep, tr );
		if ( !IsFloor( tr ) || fabsf( tr.endpos.z - flZ ) > kHoleStep )
			break;
		flZ = tr.endpos.z;
		flRoom = flFar;
	}
	return flRoom;
}

// The grid doesn't care about pipes and beams, so near deadly drops move the stop to the middle of the floor.
void CDynamesh::KeepOffBrink( DynaStop_t &stop )
{
	if ( stop.m_nWay != DYNA_WALK || !IsSquare( stop.m_iSquare, stop.m_nSerial ) )
		return;

	const DynaSquare_t &square = m_Squares[stop.m_iSquare];
	if ( square.Swims() )
		return;
	bool bDeadly[DYNA_SIDES];
	for ( int i = 0; i < DYNA_SIDES; i++ )
	{
		bDeadly[i] = square.m_iSide[i] < 0 && IsDeathBelow( stop.m_vecPos, stop.m_vecPos + Vector( g_DynaSideX[i], g_DynaSideY[i], 0 ) * kRoomAround );
		stop.m_bBrink = stop.m_bBrink || bDeadly[i];
	}
	if ( !stop.m_bBrink )
		return;

	Vector vecPos = stop.m_vecPos;
	for ( int i = 0; i < DYNA_SIDES; i++ )
	{
		if ( !bDeadly[i] )
			continue;
		const Vector vecSide( g_DynaSideX[i], g_DynaSideY[i], 0 );
		const float flEdge = RoomTowards( vecPos, vecSide );
		const float flOther = RoomTowards( vecPos, -vecSide );
		const float flAway = MIN( kOffBrink - flEdge, bDeadly[Dyna_Opposite( i )] ? ( flOther - flEdge ) * 0.5f : flOther );
		if ( flAway > 1.0f )
			vecPos -= vecSide * MIN( flAway, kMostAside );
	}

	const Vector vecUp( 0, 0, m_Mover.m_flStep );
	trace_t tr;
	Sweep( vecPos + vecUp, vecPos - vecUp, m_Mover.m_flDuckHeight - m_Mover.m_flStep, tr );
	if ( IsFloor( tr ) )
		stop.m_vecPos = tr.endpos;
}

// A boat or lift stopped here, check the jumps onto it again.
void CDynamesh::LookForLeapsTo( const Vector &vecMins, const Vector &vecMaxs )
{
	if ( !m_bActive || vecMaxs.x - vecMins.x < kLanding || vecMaxs.y - vecMins.y < kLanding )
		return;

	const float flFar = FurthestLeap();
	const int nX0 = clamp( ColumnOf( vecMins.x - flFar ), 0, DYNA_GRID_SIDE - 1 );
	const int nY0 = clamp( ColumnOf( vecMins.y - flFar ), 0, DYNA_GRID_SIDE - 1 );
	const int nX1 = clamp( ColumnOf( vecMaxs.x + flFar ), 0, DYNA_GRID_SIDE - 1 );
	const int nY1 = clamp( ColumnOf( vecMaxs.y + flFar ), 0, DYNA_GRID_SIDE - 1 );
	for ( int nY = nY0; nY <= nY1; nY++ )
	{
		for ( int nX = nX0; nX <= nX1; nX++ )
		{
			for ( int i = FirstInColumn( nX, nY ); i >= 0; i = m_Squares[i].m_iNext )
			{
				const DynaSquare_t &square = m_Squares[i];
				if ( square.m_flZ < vecMins.z - m_Mover.m_flStep || square.m_flZ > vecMaxs.z + kLeapDown || ( square.m_nFlags & DYNA_SF_CROUCH ) )
					continue;
				if ( square.m_iSide[0] < 0 || square.m_iSide[1] < 0 || square.m_iSide[2] < 0 || square.m_iSide[3] < 0 )
					Queue( i, true );
			}
		}
	}
}

// same for corners
void CDynamesh::TryLeapAcross( int iSquare, int iSide )
{
	const int iTurn = ( iSide + 1 ) & 3;
	const int nStepX = g_DynaSideX[iSide] + g_DynaSideX[iTurn];
	const int nStepY = g_DynaSideY[iSide] + g_DynaSideY[iTurn];
	const float flRise = m_Mover.m_flStep;
	const Vector vecUp = m_Squares[iSquare].Pos() + Vector( 0, 0, flRise );
	const Vector vecNext = vecUp + Vector( nStepX, nStepY, 0 ) * DYNAMESH_SQUARE_SIZE;

	trace_t tr;
	Sweep( vecUp, vecNext, m_Mover.m_flHeight, tr );
	if ( tr.startsolid || tr.fraction < 1.0f )
		return;

	Sweep( vecNext, vecNext - Vector( 0, 0, flRise + kLeapDown + kDitch ), m_Mover.m_flHeight, tr );
	if ( tr.startsolid || ( tr.fraction < 1.0f && vecNext.z - tr.endpos.z < flRise + kDitch ) )
		return;
	TryLeap( iSquare, nStepX, nStepY, ( tr.fraction < 1.0f ) ? tr.endpos.z : -FLT_MAX );
}

void CDynamesh::LookAtGround( int iSquare )
{
	DynaSquare_t &square = m_Squares[iSquare];
	const unsigned char nBefore = square.m_nGround;
	const Vector vecPos = square.Pos();

	Vector2D vecAlong( square.m_nNormalX * 0.01f, square.m_nNormalY * 0.01f );
	const float flTilt = vecAlong.LengthSqr();
	const bool bTilted = ( 1.0f - flTilt < kLevel * kLevel );
	bool bSteps = false;
	if ( bTilted )
	{
		vecAlong.NormalizeInPlace();
	}
	else
	{
		float flMost = 4.0f;
		for ( int iSide = 0; iSide < DYNA_SIDES; iSide++ )
		{
			if ( square.m_iSide[iSide] < 0 )
				continue;
			const float flApart = fabsf( m_Squares[square.m_iSide[iSide]].m_flZ - vecPos.z );
			if ( flApart > flMost )
			{
				flMost = flApart;
				vecAlong.Init( g_DynaSideX[iSide], g_DynaSideY[iSide] );
				bSteps = true;
			}
		}
	}

	if ( square.m_nFlags & DYNA_SF_HURT )
		square.m_nGround = DYNA_HURT;
	else if ( square.Swims() )
		square.m_nGround = ( square.m_nFlags & DYNA_SF_WATER ) ? DYNA_UNDERWATER : DYNA_WATER;
	else if ( square.m_nFlags & DYNA_SF_CROUCH )
		square.m_nGround = DYNA_CROUCH;
	else if ( square.m_nLow & DYNA_LOW_WET )
		square.m_nGround = DYNA_WATER;
	else if ( ( bTilted || bSteps ) && LooksLikeStairs( vecPos, vecAlong ) )
		square.m_nGround = DYNA_STAIRS;
	else
		square.m_nGround = bTilted ? DYNA_SLOPE : DYNA_FLAT;

	if ( square.m_nGround != nBefore )
		Touched( square );
}

// Stairs = flat bits with regular rises in the same direction. Traces go through playerclip, so ramps on top don't matter.
bool CDynamesh::LooksLikeStairs( const Vector &vecPos, const Vector2D &vecAlong )
{
	const float flSpacing = 4.0f;
	const int nEachWay = 10;
	const int nCount = nEachWay * 2 + 1;
	const float flStart = m_Mover.m_flDuckHeight + 12.0f;

	float flHeight[nCount];
	for ( int i = 0; i < nCount; i++ )
	{
		const float flAt = ( i - nEachWay ) * flSpacing;
		const Vector vecTop( vecPos.x + vecAlong.x * flAt, vecPos.y + vecAlong.y * flAt, vecPos.z + flStart );
		trace_t tr;
		Ray_t ray;
		ray.Init( vecTop, vecTop - Vector( 0, 0, flStart + 64.0f ) );
		enginetrace->TraceRay( ray, MASK_SOLID, &m_Filter, &tr );
		m_nTraces++;

		flHeight[i] = ( tr.startsolid || tr.fraction >= 1.0f ) ? FLT_MAX : tr.endpos.z;
	}

	int nRises = 0, nFirst = 0, nLast = 0, nShortest = nCount, nLongest = 0, nOther = 0;
	float flLow = FLT_MAX, flHigh = 0.0f;
	bool bUp = false;
	for ( int i = 1; i < nCount; i++ )
	{
		if ( flHeight[i] == FLT_MAX || flHeight[i - 1] == FLT_MAX )
			continue;

		const float flRise = flHeight[i] - flHeight[i - 1];
		const float flSize = fabsf( flRise );
		if ( flSize < 0.75f )
			continue;
		if ( flSize < 3.0f || flSize > m_Mover.m_flStep + 1.0f )
		{
			nOther++;
			continue;
		}

		if ( nRises && bUp != ( flRise > 0.0f ) )
			return false;
		bUp = ( flRise > 0.0f );
		if ( nRises )
		{
			nShortest = MIN( nShortest, i - nLast );
			nLongest = MAX( nLongest, i - nLast );
		}
		else
		{
			nFirst = i;
		}
		nLast = i;
		flLow = MIN( flLow, flSize );
		flHigh = MAX( flHigh, flSize );
		nRises++;
	}

	if ( nRises < 2 || nOther > 2 )
		return false;
	if ( nFirst > nEachWay + 4 || nLast < nEachWay - 3 )
		return false;
	return flHigh - flLow <= 3.0f && nLongest - nShortest <= 1 + nShortest / 3;
}
