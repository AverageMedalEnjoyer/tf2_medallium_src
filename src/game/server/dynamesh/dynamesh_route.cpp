// Following a route.

#include "cbase.h"
#include "dynamesh/dynamesh_internal.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static const float kReached = 20.0f;
static const float kLanded = 28.0f;			// after a jump or drop
static const float kWrongFloor = 40.0f;
static const int kLookAhead = 32;			// stops
static const float kOffTheRoute = 140.0f;
static const float kDuckAhead = 64.0f;		// ducking takes a moment

static const float kRunUp = 26.0f;			// before the obstacle
static const float kEdge = 8.0f;			// before a gap

static const float kCaught = 0.3f;			// secs without progress
static const float kStuckWalking = 1.8f;
static const float kStuckHopping = 3.0f;
static const float kStuckClimbing = 8.0f;
static const float kStuckInWater = 4.0f;
static const float kStuckAtDoor = 6.0f;

static const float kSliding = 50.0f;		// sideways speed
static const float kPastLadder = 24.0f;		// ladder is against a wall
static const float kLadderQueue = 120.0f;
static const float kLadderTurn = 12.0f;
static const float kLeapAside = 8.0f;		// more precise than jumps
static const float kLeapSliding = 30.0f;
static const float kLineUp = 28.0f;
static const float kBraking = 0.1f;			// secs
static const float kNearGap = 80.0f;
static const float kFlying = 100.0f;
static const float kSameTry = 1.5f;
static const float kLastBit = 200.0f;
static const float kOffSpeed = 20.0f;
static const float kCorrecting = 2.0f;
static const int kMostRunUps = 2;
static const int kMostShortOnes = 2;
static const float kShortRunUp = 24.0f;
static const float kLongLeap = 200.0f;		// speed
static const float kTooSlowFor = 1.0f;
static const float kFurther = 16.0f;
static const float kLastLook = 48.0f;
static const float kShort = 20.0f;
static const float kMoving = 20.0f;
static const float kFellShort = 40.0f;		// missed the landing
static const float kWedged = 1.0f;			// secs in the air without moving
static const float kSlowDeath = 20.0f;		// can still die from the last step
static const float kSunk = 64.0f;			// may be this far from where it floats
static const float kLowAhead = 48.0f;
static const float kLowBehind = 40.0f;
static const float kDiveAhead = 64.0f;
static const float kHeldUnder = 0.15f;		// secs without progress
static const float kCaughtOnRock = 1.0f;	// looks clear but isn't
static const float kSwallowed = 16.0f;
static const float kFeel = 48.0f;
static const float kFarDown = 24.0f;
static const float kGasp = 2.0f;			// secs of air left

CDynameshRoute::CDynameshRoute()
{
	m_bListed = false;
	m_bWaiting = false;
	m_bComeBack = m_bNoLeaps = false;
	m_bRuns = false;
	m_nWindSeen = 0;
	m_flLastGood = 0.0f;
	m_flOnRock = 0.0f;
	m_vecFree.Init();
	m_nPartials = 0;
	memset( &m_Rider, 0, sizeof( m_Rider ) );
	Clear();
}

CDynameshRoute::~CDynameshRoute()
{
	if ( m_bListed )
		g_Dynamesh.RemoveRoute( this );
}

void CDynameshRoute::Clear( void )
{
	if ( m_bWaiting && m_bListed )
		g_Dynamesh.Forget( this );

	m_Stops.RemoveAll();
	m_iStop = m_iAim = 0;
	m_vecGoal.Init();
	m_vecAskedFrom.Init();
	m_vecAskedGoal.Init();
	m_vecPlannedGoal.Init();
	m_flNextAsk = m_flPlanned = m_flNextCheck = m_flNextAim = m_flLastFollow = 0.0f;
	m_flOnStop = 0.0f;
	m_flNearest = FLT_MAX;
	m_vecTried.Init();
	m_vecTriedFrom.Init();
	m_flTried = -FLT_MAX;
	m_flTriedFor = m_flTriedNearest = 0.0f;
	m_nTriedRunUps = 0;
	m_bPlannedEarly = false;
	m_vecAfloat.Init();
	m_flAfloat = 0.0f;
	m_vecSeeded = vec3_invalid;
	m_flOnGround = 0.0f;
	m_flTurn = 0.0f;
	m_iLooked = 0;
	m_flRunUp = 0.0f;
	m_nRunUps = 0;
	m_flLeapLine = FLT_MAX;
	m_bLegsUp = false;
	m_flFurther = 0.0f;
	m_nDetour = 0;
	m_flDetour = m_flNextFeel = m_flNextGoalLook = 0.0f;
	m_bGoalBelow = m_bGasps = m_bForAir = false;
	m_hOnto = NULL;
	m_vecOnto.Init();
	m_hDoor = NULL;
	m_flNextDoorLook = 0.0f;
	m_bWaiting = m_bPartial = m_bFailed = m_bReplan = false;
}

void CDynameshRoute::ComeBack( bool bComeBack, bool bNoLeaps )
{
	if ( m_bComeBack == bComeBack && m_bNoLeaps == bNoLeaps )
		return;
	m_bComeBack = bComeBack;
	m_bNoLeaps = bNoLeaps;
	m_bReplan = true;
}

void CDynameshRoute::SetRider( const DynaRider_t &rider )
{
	if ( m_Rider.m_nTeam != rider.m_nTeam || m_Rider.m_nTaste != rider.m_nTaste )
		m_bReplan = true;
	m_Rider = rider;
}

bool CDynameshRoute::Look( const Vector &vecFrom, const Vector &vecGoal )
{
	if ( m_bWaiting )
		return false;
	if ( m_flPlanned > 0.0f && m_vecPlannedGoal == vecGoal )
		return true;
	Ask( vecFrom, vecGoal );
	return false;
}

bool CDynameshRoute::IsAnswered( const Vector &vecGoal ) const
{
	return !m_bWaiting && m_flPlanned > 0.0f && m_vecPlannedGoal.DistToSqr( vecGoal ) < Square( 48.0f );
}

void CDynameshRoute::Ask( const Vector &vecFrom, const Vector &vecGoal )
{
	if ( !m_bListed )
	{
		g_Dynamesh.AddRoute( this );
		m_bListed = true;
	}

	m_vecAskedFrom = vecFrom;
	m_vecAskedGoal = vecGoal;
	m_bWaiting = true;
	m_nWindSeen = g_Dynamesh.WindStamp();

	// so they don't all ask at once. Short routes are cheap, unless there's no way.
	const float flFar = m_bPartial ? 1.0f : clamp( vecFrom.DistTo( vecGoal ) / 1000.0f, 0.2f, 1.0f );
	m_flNextAsk = gpGlobals->curtime + RandomFloat( 0.4f, 0.7f ) * flFar;
	g_Dynamesh.Ask( this );
}

void CDynameshRoute::Answer( bool bFound, bool bPartial )
{
	m_nPartials = ( !bPartial || GoalMoved( m_vecAskedGoal ) > 96.0f ) ? 0 : MIN( m_nPartials + 1, 6 );
	m_bWaiting = false;
	m_bReplan = false;
	m_bFailed = !bFound;
	m_bPartial = bPartial;
	m_bPlannedEarly = !g_Dynamesh.IsComplete();
	m_flPlanned = gpGlobals->curtime;
	m_vecPlannedGoal = m_vecAskedGoal;
	if ( !bFound )
	{
		m_Stops.RemoveAll();
		m_flNextAsk = gpGlobals->curtime + 1.0f;
	}
	m_flNextAim = 0.0f;
	SetStop( 0 );
	m_iAim = m_iLooked = 0;
}

void CDynameshRoute::SetStop( int iStop )
{
	m_iStop = iStop;
	m_flOnStop = 0.0f;
	m_flNearest = FLT_MAX;
	m_flRunUp = 0.0f;
	m_nRunUps = 0;
	m_flLeapLine = FLT_MAX;
	m_flFurther = 0.0f;
	m_hOnto = NULL;
}

void CDynameshRoute::HeldUp( void )
{
	m_flTried = -FLT_MAX;
	m_flOnStop = 0.0f;
	m_flNearest = FLT_MAX;
}

bool CDynameshRoute::FindEnd( Vector &vecEnd ) const
{
	if ( !m_Stops.Count() )
		return false;

	vecEnd = m_Stops.Tail().m_vecPos;
	return true;
}

float CDynameshRoute::DistanceLeft( const Vector &vecFrom ) const
{
	if ( !HasRoute() )
		return 0.0f;

	float flLeft = vecFrom.DistTo( m_Stops[m_iStop].m_vecPos );
	for ( int i = m_iStop + 1; i < m_Stops.Count(); i++ )
		flLeft += m_Stops[i].m_vecPos.DistTo( m_Stops[i - 1].m_vecPos );
	return flLeft;
}

bool CDynameshRoute::StillGood( const Vector &vecFeet ) const
{
	const int iEnd = MIN( m_Stops.Count(), m_iStop + kLookAhead );
	for ( int i = MAX( m_iStop, 1 ); i < iEnd; i++ )
	{
		if ( !g_Dynamesh.IsWay( m_Stops[i - 1], m_Stops[i] ) )
			return false;
	}
	return !IntoWind( vecFeet );
}

// Next part goes through a wind that's on, or comes back too soon. Can still turn around.
bool CDynameshRoute::IntoWind( const Vector &vecFeet ) const
{
	const int iEnd = MIN( m_Stops.Count(), m_iStop + kLookAhead );
	for ( int i = MAX( m_iStop, 1 ); i < iEnd; i++ )
	{
		if ( !g_Dynamesh.IsBlown( m_Stops[i] ) )
			continue;
		if ( m_bRuns && g_Dynamesh.IsBlown( m_Stops[i - 1] ) )
			return false;

		float flFar = 0.0f;
		for ( int j = i; j < m_Stops.Count() && g_Dynamesh.IsBlown( m_Stops[j] ) && !g_Dynamesh.IsShelter( m_Stops[j] ); j++ )
			flFar += m_Stops[j].m_vecPos.DistTo( ( j == m_iStop ) ? vecFeet : m_Stops[j - 1].m_vecPos );
		return g_Dynamesh.IsBlownAway( m_Stops[i - 1].m_iSquare, m_Stops[i].m_iSquare, flFar, m_Stops[i].m_nWay == DYNA_LADDER, i == m_iStop && !g_Dynamesh.WindAt( vecFeet ) );
	}
	return false;
}

// door's going up, crouch less
void CDynameshRoute::LookOverhead( void )
{
	const int iEnd = MIN( m_Stops.Count(), m_iStop + kLookAhead );
	for ( int i = MAX( m_iStop, 1 ); i < iEnd; i++ )
		m_Stops[i].m_bCrouch = g_Dynamesh.NeedsCrouch( ( m_Stops[i].m_nWay == DYNA_WALK ) ? m_Stops[i - 1].m_iSquare : -1, m_Stops[i].m_iSquare );
}

bool CDynameshRoute::IsLowAhead( const Vector &vecFeet ) const
{
	for ( int i = m_iStop; i < m_Stops.Count() && m_Stops[i].m_nWay == DYNA_WALK; i++ )
	{
		if ( m_Stops[i].m_bCrouch )
			return true;
		if ( m_Stops[i].m_vecPos.AsVector2D().DistToSqr( vecFeet.AsVector2D() ) > Square( kDuckAhead ) )
			return false;
	}
	return false;
}

// Near it, or right below with nothing in between. flTop: -FLT_MAX the first time.
bool CDynameshRoute::IsSameWater( const DynaStop_t &stop, const Vector &vecFeet, float &flTop ) const
{
	if ( fabsf( stop.m_vecPos.z - vecFeet.z ) <= kSunk )
		return true;
	if ( stop.m_vecPos.z < vecFeet.z )
		return false;
	if ( flTop == -FLT_MAX )
		flTop = g_Dynamesh.TopOf( vecFeet );
	return stop.m_vecPos.z <= flTop + 8.0f;
}

// drops the stops it already passed
void CDynameshRoute::Advance( const Vector &vecFeet, bool bOnGround, bool bSwims )
{
	float flTop = -FLT_MAX;
	while ( m_iStop < m_Stops.Count() )
	{
		const DynaStop_t &stop = m_Stops[m_iStop];
		if ( stop.m_nWay != DYNA_WALK )
		{
			if ( !bOnGround )
				return;

			const Vector2D vecLeft( stop.m_vecPos.x - vecFeet.x, stop.m_vecPos.y - vecFeet.y );
			Vector2D vecAlong( stop.m_vecPos.x - stop.m_vecTakeOff.x, stop.m_vecPos.y - stop.m_vecTakeOff.y );
			vecAlong.NormalizeInPlace();
			const bool bPast = ( stop.m_nWay != DYNA_LADDER && vecLeft.Dot( vecAlong ) < 4.0f && vecLeft.LengthSqr() < Square( 64.0f ) );
			if ( ( bSwims && stop.m_bSwims ) ? !IsSameWater( stop, vecFeet, flTop ) : fabsf( vecFeet.z - stop.m_vecPos.z ) > 20.0f )
			{
				// landed next to it
				if ( stop.m_nWay == DYNA_JUMP || stop.m_nWay == DYNA_DROP )
				{
					const float flAway = MIN( vecLeft.Length(), ( stop.m_vecTakeOff - vecFeet ).Length2D() );
					if ( ( bPast && vecFeet.z < stop.m_vecPos.z ) || flAway > kOffTheRoute || ( stop.m_nWay == DYNA_DROP && vecFeet.z < stop.m_vecTakeOff.z - kFellShort ) )
						m_bReplan = true;
				}
				return;
			}
			if ( !bPast && vecLeft.LengthSqr() > Square( kLanded ) )
			{
				if ( stop.m_nWay == DYNA_DROP && vecFeet.z < stop.m_vecTakeOff.z - kFellShort && vecLeft.LengthSqr() > Square( kOffTheRoute ) )
					m_bReplan = true;
				return;
			}
			g_Dynamesh.PraiseStop( stop );
			SetStop( m_iStop + 1 );
			continue;
		}

		int iNearest = -1;
		float flNearest = FLT_MAX;
		for ( int i = m_iStop; i < m_Stops.Count() && i <= MAX( m_iAim, m_iStop + 2 ) && m_Stops[i].m_nWay == DYNA_WALK; i++ )
		{
			if ( ( bSwims && m_Stops[i].m_bSwims ) ? !IsSameWater( m_Stops[i], vecFeet, flTop ) : fabsf( m_Stops[i].m_vecPos.z - vecFeet.z ) > kWrongFloor )
				continue;
			const float flApart = ( m_Stops[i].m_vecPos.AsVector2D() - vecFeet.AsVector2D() ).LengthSqr();
			if ( flApart < flNearest )
			{
				flNearest = flApart;
				iNearest = i;
			}
		}
		if ( iNearest < 0 )
		{
			if ( bOnGround )
				m_bReplan = true;
			return;
		}

		if ( flNearest < Square( kReached ) )
		{
			g_Dynamesh.PraiseStop( m_Stops[iNearest] );
			SetStop( iNearest + 1 );
			continue;
		}
		if ( iNearest > m_iStop )
			SetStop( iNearest );
		else if ( flNearest > Square( kOffTheRoute ) && bOnGround )
			m_bReplan = true;
		return;
	}
}

// furthest stop in a straight line
void CDynameshRoute::PickAim( const Vector &vecFeet, bool bSwims )
{
	if ( m_iAim >= m_iStop && gpGlobals->curtime < m_flNextAim )
		return;
	m_flNextAim = gpGlobals->curtime + 0.15f;
	m_iAim = m_iStop;

	const int iSquare = g_Dynamesh.NearestSquare( vecFeet, 24.0f, bSwims ? kSunk : 24.0f, bSwims ? kSunk : 32.0f );
	if ( iSquare < 0 )
		return;

	int iLast = m_iStop;
	while ( iLast + 1 < m_Stops.Count() && iLast - m_iStop < kLookAhead && m_Stops[iLast + 1].m_nWay == DYNA_WALK && !m_Stops[iLast + 1].m_bCrouch && !m_Stops[iLast].m_bBrink )
		iLast++;
	for ( int n = iLast - m_iStop; n > 0; n -= MAX( 1, n / 4 ) )
	{
		if ( g_Dynamesh.CanWalkStraight( iSquare, vecFeet, m_Stops[m_iStop + n].m_vecPos ) && !g_Dynamesh.CrossesPerch( m_Rider.m_iPlayer, vecFeet, m_Stops[m_iStop + n].m_vecPos ) )
		{
			m_iAim = m_iStop + n;
			return;
		}
	}
}

// stuck on something the mesh doesn't see, or can't make the jump
void CDynameshRoute::GiveUpOnStop( void )
{
	const DynaStop_t &stop = m_Stops[m_iStop];
	DevMsg( "dynamesh: a bot can't get to %.0f %.0f %.0f (way %d, from %.0f %.0f %.0f)\n", VectorExpand( stop.m_vecPos ), stop.m_nWay, VectorExpand( stop.m_vecTakeOff ) );
	g_Dynamesh.BlameStop( m_iStop > 0 ? &m_Stops[m_iStop - 1] : NULL, stop );
	HeldUp();
	m_bReplan = true;
}

void CDynameshRoute::Died( void )
{
	if ( m_flLastGood > 0.0f && gpGlobals->curtime >= m_flLastGood && gpGlobals->curtime < m_flLastGood + kSlowDeath && g_Dynamesh.IsActive() )
		g_Dynamesh.BlameStop( &m_LastFrom, m_LastTo, true );
	m_flLastGood = 0.0f;
}

// Caught on a door frame. Look for the offset that gets it around.
Vector CDynameshRoute::SlipPast( CBasePlayer *pBot, const Vector &vecFeet, const Vector &vecTo )
{
	static const float flAside[] = { 0, 2, -2, 5, -5, 10, -10, 16, -16 };

	const Vector vecLeft = vecTo - vecFeet;
	const bool bAlongX = fabsf( vecLeft.x ) > fabsf( vecLeft.y );
	const float flAhead = bAlongX ? vecLeft.x : vecLeft.y;
	const float flLevel = bAlongX ? vecLeft.y : vecLeft.x;
	const float flFeel = clamp( flAhead, -20.0f, 20.0f );
	const Vector vecAhead = bAlongX ? Vector( flFeel, 0, 0 ) : Vector( 0, flFeel, 0 );
	const Vector vecStart = vecFeet + Vector( 0, 0, g_Dynamesh.Mover().m_flStep );

	// move hull, the hit hull is taller when crouched
	const float flHalf = g_Dynamesh.Mover().m_flHalfWidth;
	const float flTall = ( pBot->GetFlags() & FL_DUCKING ) ? g_Dynamesh.Mover().m_flDuckHeight : g_Dynamesh.Mover().m_flHeight;
	const Vector vecMins( -flHalf, -flHalf, 0 );
	const Vector vecMaxs( flHalf, flHalf, flTall - g_Dynamesh.Mover().m_flStep );

	for ( int i = 0; i < ARRAYSIZE( flAside ); i++ )
	{
		const float flSide = flLevel + flAside[i];
		const Vector vecSide = bAlongX ? Vector( 0, flSide, 0 ) : Vector( flSide, 0, 0 );
		trace_t tr;
		UTIL_TraceHull( vecStart, vecStart + vecSide, vecMins, vecMaxs, g_Dynamesh.Host()->SolidMask( pBot ), pBot, COLLISION_GROUP_PLAYER_MOVEMENT, &tr );
		if ( tr.startsolid || tr.fraction < 1.0f )
			continue;
		UTIL_TraceHull( vecStart + vecSide, vecStart + vecSide + vecAhead, vecMins, vecMaxs, g_Dynamesh.Host()->SolidMask( pBot ), pBot, COLLISION_GROUP_PLAYER_MOVEMENT, &tr );
		if ( tr.startsolid || tr.fraction < 1.0f )
			continue;
		return vecFeet + vecSide + ( fabsf( flSide ) > 4.0f ? vec3_origin : vecAhead );
	}
	return vecTo;
}

void CDynameshRoute::LookForDoor( const Vector &vecFrom, const Vector &vecTo )
{
	if ( gpGlobals->curtime < m_flNextDoorLook )
		return;
	m_flNextDoorLook = gpGlobals->curtime + 0.1f;
	m_hDoor = g_Dynamesh.DoorBetween( vecFrom, vecTo );
}

void CDynameshRoute::SteerHop( CBasePlayer *pBot, const DynaStop_t &stop, DynaSteer_t &steer )
{
	const Vector vecFeet = pBot->GetAbsOrigin();
	steer.m_bExact = true;

	if ( stop.m_nWay == DYNA_LADDER )
	{
		// jumped off, go on to the end
		if ( pBot->GetMoveType() != MOVETYPE_LADDER && !( pBot->GetFlags() & FL_ONGROUND ) &&
			 vecFeet.DistToSqr( stop.m_vecLand ) < vecFeet.DistToSqr( stop.m_vecTakeOff ) )
		{
			steer.m_vecTarget = stop.m_vecPos;
			return;
		}

		if ( pBot->GetMoveType() != MOVETYPE_LADDER && ( pBot->GetFlags() & FL_ONGROUND ) && ( stop.m_vecTakeOff - vecFeet ).Length2D() < kLadderQueue &&
			 IsNotMyTurn( g_Dynamesh.IsLadderTaken( pBot, stop.m_vecTakeOff, stop.m_vecLand ), kLadderTurn ) )
		{
			steer.m_vecTarget = stop.m_vecTakeOff;
			steer.m_flSpeed = 0.0f;
			steer.m_bWaits = true;
			HeldUp();
			return;
		}

		// got shoved aside, the ladder itself may be in the way
		if ( pBot->GetMoveType() != MOVETYPE_LADDER && m_iStop > 0 && ( pBot->GetFlags() & FL_ONGROUND ) &&
			 g_Dynamesh.IsBlocked( vecFeet, stop.m_vecTakeOff, kPastLadder ) )
		{
			const Vector &vecBefore = m_Stops[m_iStop - 1].m_vecPos;
			if ( ( vecBefore - vecFeet ).Length2D() > 10.0f )
			{
				steer.m_vecTarget = vecBefore;
				return;
			}
		}

		steer.m_bLadder = true;
		steer.m_vecTarget = ( pBot->GetMoveType() == MOVETYPE_LADDER ) ? stop.m_vecPos : stop.m_vecTakeOff;
		steer.m_vecLadderEnd = stop.m_vecLand;
		steer.m_vecLadderOff = stop.m_vecPos;
		steer.m_bLadderJump = !g_Dynamesh.LadderDismount( stop.m_vecLand, stop.m_vecPos, steer.m_vecLadderOff );
		return;
	}
	if ( stop.m_nWay == DYNA_WIND )
	{
		SteerWind( pBot, stop, steer );
		return;
	}
	if ( stop.m_nWay == DYNA_SWIM )
	{
		SteerSwim( pBot, stop, steer );
		return;
	}
	if ( steer.m_bSwim && stop.m_nWay != DYNA_DOOR )
	{
		steer.m_vecTarget = stop.m_vecPos;
		return;
	}
	if ( stop.m_nWay == DYNA_DROP && stop.m_bHole )
	{
		// stay over the middle
		const float flAway = ( stop.m_vecTakeOff - vecFeet ).Length2D();
		steer.m_vecTarget = stop.m_vecTakeOff;
		steer.m_flSpeed = clamp( flAway / 40.0f, 0.2f, 1.0f );
		if ( !( pBot->GetFlags() & FL_ONGROUND ) && vecFeet.z < stop.m_vecTakeOff.z - g_Dynamesh.Mover().m_flHeight )
			SteerLanding( pBot, stop, steer );
		return;
	}

	// past the middle, or it slows down mid-air
	Vector2D vecAlong( stop.m_vecPos.x - stop.m_vecTakeOff.x, stop.m_vecPos.y - stop.m_vecTakeOff.y );
	vecAlong.NormalizeInPlace();
	const Vector2D vecToWall( stop.m_vecTakeOff.x - vecFeet.x, stop.m_vecTakeOff.y - vecFeet.y );
	const float flAside = fabsf( vecToWall.x * vecAlong.y - vecToWall.y * vecAlong.x );
	if ( stop.m_nWay == DYNA_DOOR )
	{
		LookForDoor( vecFeet, stop.m_vecPos );
		steer.m_pDoor = m_hDoor;
		steer.m_bDuck = stop.m_bCrouch || ( m_iStop > 0 && m_Stops[m_iStop - 1].m_bCrouch );
		steer.m_vecTarget = ( flAside > 4.0f && vecToWall.Dot( vecAlong ) > -16.0f ) ? stop.m_vecTakeOff : stop.m_vecPos;
		return;
	}

	// walk off slowly and brake in the air
	steer.m_vecTarget = stop.m_vecPos + Vector( vecAlong.x, vecAlong.y, 0 ) * 8.0f;
	if ( stop.m_nWay == DYNA_DROP )
	{
		if ( !( pBot->GetFlags() & FL_ONGROUND ) )
		{
			if ( vecToWall.Dot( vecAlong ) < 0.0f || vecFeet.z < stop.m_vecTakeOff.z - g_Dynamesh.Mover().m_flStep )
				SteerLanding( pBot, stop, steer );
		}
		else if ( m_iStop > 0 && vecFeet.z > stop.m_vecTakeOff.z - g_Dynamesh.Mover().m_flStep )
		{
			// a steep slope can lead back under the edge
			Vector vecOut = stop.m_vecTakeOff - m_Stops[m_iStop - 1].m_vecPos;
			vecOut.z = 0.0f;
			if ( VectorNormalize( vecOut ) > 4.0f && ( stop.m_vecPos - stop.m_vecTakeOff ).Dot( vecOut ) < 12.0f )
				steer.m_vecTarget = stop.m_vecTakeOff + vecOut * 24.0f;
		}
		return;
	}

	const bool bLeap = IsLeap( stop );
	if ( !( pBot->GetFlags() & FL_ONGROUND ) )
	{
		if ( bLeap )
		{
			SteerLanding( pBot, stop, steer );
			steer.m_bDuck = m_bLegsUp;
		}
		else
		{
			// don't fly over something narrow
			if ( vecFeet.z > stop.m_flOverZ - 2.0f && pBot->GetAbsVelocity().AsVector2D().Dot( vecAlong ) > kFlying )
				SteerLanding( pBot, stop, steer );
			steer.m_bDuck = vecFeet.z < stop.m_flOverZ + 24.0f;
			steer.m_bFallsShort = pBot->GetAbsVelocity().z < 0.0f && vecFeet.z < stop.m_flOverZ - 2.0f && vecToWall.Dot( vecAlong ) > -8.0f;
		}
		return;
	}
	if ( bLeap )
	{
		SteerLeap( pBot, stop, steer );
		return;
	}

	// up on the sill
	if ( vecFeet.z > stop.m_vecTakeOff.z + g_Dynamesh.Mover().m_flStep && vecFeet.z > stop.m_vecPos.z + 4.0f )
	{
		steer.m_bDuck = g_Dynamesh.IsLowTowards( vecFeet, stop.m_vecPos );
		if ( m_flOnStop > kCaught )
			steer.m_vecTarget = SlipPast( pBot, vecFeet, steer.m_vecTarget );
		return;
	}

	const float flAhead = vecToWall.Dot( vecAlong );

	// line up first, sideways speed carries on in the air
	const Vector &vecSpeed = pBot->GetAbsVelocity();
	const float flSliding = fabsf( vecSpeed.x * vecAlong.y - vecSpeed.y * vecAlong.x );
	if ( flAside > 10.0f || flSliding > kSliding )
	{
		steer.m_vecTarget = stop.m_vecTakeOff;
		steer.m_flSpeed = clamp( vecToWall.Length() / 48.0f, 0.25f, 1.0f );
		if ( flAside > 14.0f || flSliding > kSliding )
			return;
	}
	if ( fabsf( vecFeet.z - stop.m_vecTakeOff.z ) < 24.0f && flAhead < kRunUp )
		steer.m_bJump = true;
}

static const float kInLine = 5.0f;
static const float kInLineSpeed = 20.0f;
static const float kBesideIt = 12.0f;
static const float kStuckFloating = 25.0f;
static const float kInTime = 32.0f;
static const float kMyTurn = 30.0f;
static const float kQueueUp = 280.0f;
bool CDynameshRoute::IsLastBit( void ) const
{
	if ( !HasRoute() || m_Stops.Count() - m_iStop > 3 )
		return false;
	for ( int i = m_iStop; i < m_Stops.Count(); i++ )
	{
		if ( m_Stops[i].m_nWay != DYNA_WALK )
			return false;
	}
	return true;
}

bool CDynameshRoute::IsHopping( void ) const
{
	return HasRoute() && m_Stops[m_iStop].m_nWay != DYNA_WALK;
}

bool CDynameshRoute::LastDrop( Vector &vecLand ) const
{
	for ( int i = m_Stops.Count() - 1; i >= m_iStop; i-- )
	{
		if ( m_Stops[i].m_iHop >= 0 && g_Dynamesh.IsOneWay( g_Dynamesh.GetHop( m_Stops[i].m_iHop ) ) )
		{
			vecLand = m_Stops[i].m_vecPos;
			return true;
		}
	}
	return false;
}

bool CDynameshRoute::NextDrop( const Vector &vecFrom, float flWithin, float &flAhead, Vector &vecLand ) const
{
	bool bFound = false;
	float flWay = 0.0f;
	Vector vecAt = vecFrom;
	for ( int i = m_iStop; i < m_Stops.Count() && flWay < flWithin; i++ )
	{
		if ( m_Stops[i].m_iHop >= 0 && g_Dynamesh.MayBeOneWay( g_Dynamesh.GetHop( m_Stops[i].m_iHop ) ) )
		{
			if ( !bFound )
				flAhead = flWay;
			bFound = true;
			vecLand = m_Stops[i].m_vecPos;
		}
		flWay += vecAt.DistTo( m_Stops[i].m_vecPos );
		vecAt = m_Stops[i].m_vecPos;
	}
	return bFound;
}

bool CDynameshRoute::PastWind( Vector &vecOut ) const
{
	bool bIn = false;
	for ( int i = m_iStop; i < m_Stops.Count(); i++ )
	{
		const bool bBlown = g_Dynamesh.IsBlown( m_Stops[i] );
		if ( bIn && !bBlown )
		{
			// leave room for the next one
			for ( int n = 0; n < 3 && i + 1 < m_Stops.Count() && m_Stops[i + 1].m_nWay == DYNA_WALK && !g_Dynamesh.IsBlown( m_Stops[i + 1] ); n++ )
				i++;
			vecOut = m_Stops[i].m_vecPos;
			return true;
		}
		bIn = bIn || bBlown;
	}
	return false;
}

static const float kBrinkSpeed = 0.6f;		// braking at a run takes longer

// one at a time on ladders and updrafts, or they push each other off
bool CDynameshRoute::IsNotMyTurn( bool bTaken, float flMost )
{
	if ( !bTaken )
		return false;
	if ( m_flTurn == 0.0f || fabsf( gpGlobals->curtime - m_flTurnAsked ) > 2.0f )
		m_flTurn = gpGlobals->curtime;
	m_flTurnAsked = gpGlobals->curtime;
	return gpGlobals->curtime < m_flTurn + flMost;
}

// Air control is weak, so line up before going in and stay a bit off the wall.
void CDynameshRoute::SteerWind( CBasePlayer *pBot, const DynaStop_t &stop, DynaSteer_t &steer, bool bWait )
{
	const Vector vecFeet = pBot->GetAbsOrigin();
	steer.m_vecTarget = stop.m_vecTakeOff;
	if ( pBot->GetFlags() & FL_ONGROUND )
	{
		if ( m_iStop < 1 )
			return;
		const Vector &vecBefore = m_Stops[m_iStop - 1].m_vecPos;
		if ( vecFeet.DistToSqr( stop.m_vecPos ) < vecFeet.DistToSqr( vecBefore ) )
		{
			steer.m_vecTarget = stop.m_vecPos;
			return;
		}

		if ( IsNotMyTurn( g_Dynamesh.IsWindTaken( pBot, stop.m_vecTakeOff ), kMyTurn ) )
		{
			steer.m_vecTarget = vecBefore;
			steer.m_flSpeed = clamp( ( vecFeet - vecBefore ).Length2D() / 40.0f, 0.0f, 1.0f );
			HeldUp();
			return;
		}
		Vector2D vecAlong( stop.m_vecTakeOff.x - vecBefore.x, stop.m_vecTakeOff.y - vecBefore.y );
		vecAlong.NormalizeInPlace();
		const Vector2D vecAside( -vecAlong.y, vecAlong.x );
		const Vector2D vecOffIt( vecFeet.x - vecBefore.x, vecFeet.y - vecBefore.y );
		if ( fabsf( vecOffIt.Dot( vecAside ) ) > kInLine || fabsf( pBot->GetAbsVelocity().AsVector2D().Dot( vecAside ) ) > kInLineSpeed )
		{
			steer.m_vecTarget = vecBefore;
			steer.m_flSpeed = clamp( vecOffIt.Length() / 40.0f, 0.15f, 1.0f );
		}
		return;
	}

	steer.m_bFloating = true;
	Vector vecHold = stop.m_vecTakeOff;
	if ( bWait || ( vecFeet.z <= stop.m_vecPos.z - 2.0f && ( vecHold - vecFeet ).Length2D() > kInTime ) )
	{
		// won't make it, go under the closest roof
		if ( !g_Dynamesh.FloatTo( vecFeet, stop.m_vecLand, vecHold ) )
			vecHold = stop.m_vecLand;
	}
	else if ( vecFeet.z > stop.m_vecPos.z - 2.0f )
	{
		Vector2D vecOut( stop.m_vecPos.x - stop.m_vecLand.x, stop.m_vecPos.y - stop.m_vecLand.y );
		vecOut.NormalizeInPlace();
		const Vector2D vecPast( vecFeet.x - stop.m_vecLand.x, vecFeet.y - stop.m_vecLand.y );
		const float flAside = fabsf( vecPast.x * vecOut.y - vecPast.y * vecOut.x );
		if ( ( vecPast.Dot( vecOut ) > -kBesideIt && flAside < kBesideIt ) || !g_Dynamesh.FloatTo( vecFeet, stop.m_vecLand, vecHold ) )
		{
			steer.m_vecTarget = stop.m_vecPos + Vector( vecOut.x, vecOut.y, 0 ) * 24.0f;
			return;
		}
	}
	Vector vecOff = vecHold - ( vecFeet + pBot->GetAbsVelocity() * 0.15f );
	vecOff.z = 0.0f;
	const float flOff = VectorNormalize( vecOff );
	steer.m_vecTarget = vecFeet + vecOff * 40.0f;
	steer.m_flSpeed = clamp( flOff / 16.0f, 0.05f, 1.0f );
}

// lowest ceiling just ahead or still above it, or up to where it can stand
float CDynameshRoute::SwimHeight( const Vector &vecFeet ) const
{
	const DynaStop_t &stop = m_Stops[m_iStop];
	float flZ = stop.m_vecPos.z + ( stop.m_bSwims ? 0.0f : 4.0f );
	if ( m_iStop > 0 && m_Stops[m_iStop - 1].m_bSwims && ( m_Stops[m_iStop - 1].m_vecPos - vecFeet ).Length2D() < kLowBehind )
		flZ = MIN( flZ, m_Stops[m_iStop - 1].m_vecPos.z );
	for ( int i = m_iStop + 1; i < m_Stops.Count() && m_Stops[i].m_bSwims; i++ )
	{
		if ( m_Stops[i].m_nWay != DYNA_WALK )
		{
			if ( m_Stops[i].m_nWay == DYNA_SWIM && ( m_Stops[i].m_vecTakeOff - vecFeet ).Length2D() < kDiveAhead )
				flZ = MIN( flZ, m_Stops[i].m_flOverZ );
			break;
		}
		if ( ( m_Stops[i].m_vecPos - vecFeet ).Length2D() > kLowAhead )
			break;
		flZ = MIN( flZ, m_Stops[i].m_vecPos.z );
	}
	return flZ;
}

static bool Dyna_FitsIn( CBasePlayer *pBot, const Vector &vecAt )
{
	trace_t tr;
	UTIL_TraceEntity( pBot, vecAt, vecAt, g_Dynamesh.Host()->SolidMask( pBot ), pBot, COLLISION_GROUP_PLAYER_MOVEMENT, &tr );
	return !tr.startsolid && tr.fraction >= 1.0f;
}

// Moves and sweeps can end up inside of terrain without hitting it.
static bool Dyna_CanSwim( CBasePlayer *pBot, const Vector &vecFrom, const Vector &vecTo, bool bRock = false )
{
	trace_t tr;
	UTIL_TraceEntity( pBot, vecFrom, vecTo, g_Dynamesh.Host()->SolidMask( pBot ), pBot, COLLISION_GROUP_PLAYER_MOVEMENT, &tr );
	if ( tr.startsolid || tr.fraction < 1.0f || !Dyna_FitsIn( pBot, vecTo ) )
		return false;

	const int nSteps = bRock ? (int)( vecFrom.DistTo( vecTo ) / 16.0f ) : 0;
	for ( int i = 1; i <= nSteps; i++ )
	{
		if ( !Dyna_FitsIn( pBot, vecFrom + ( vecTo - vecFrom ) * ( (float)i / ( nSteps + 1 ) ) ) )
			return false;
	}
	return true;
}

// It never gets out of there again, so that step didn't happen.
void CDynameshRoute::KeepOutOfRock( CBasePlayer *pBot )
{
	const Vector vecFeet = pBot->GetAbsOrigin();
	trace_t tr;
	UTIL_TraceEntity( pBot, vecFeet, vecFeet, MASK_PLAYERSOLID, pBot, COLLISION_GROUP_PLAYER_MOVEMENT, &tr );
	if ( !tr.startsolid )
	{
		m_vecFree = vecFeet;
		return;
	}
	if ( !tr.m_pEnt || !tr.m_pEnt->IsWorld() || vecFeet.DistTo( m_vecFree ) > kSwallowed )
		return;

	pBot->SetAbsOrigin( m_vecFree );
	pBot->SetAbsVelocity( vec3_origin );
	m_flOnRock = gpGlobals->curtime + 1.0f;
	m_nDetour = 0;
}

// Is something in the way? Then the closest way over, under or around it.
void CDynameshRoute::FindDetour( CBasePlayer *pBot, const DynaSteer_t &steer )
{
	static const float flFar[] = { 16, 32, 56, 80, 112, 160, 224 };
	static const int nWays[][2] = { { 0, 1 }, { 0, -1 }, { 1, 0 }, { -1, 0 }, { 1, 1 }, { -1, 1 }, { 1, -1 }, { -1, -1 } };

	const Vector vecFeet = pBot->GetAbsOrigin();
	const float flUp = steer.m_flSwimZ - vecFeet.z;
	Vector vecAhead( steer.m_vecTarget.x - vecFeet.x, steer.m_vecTarget.y - vecFeet.y, 0 );
	const float flAway = VectorNormalize( vecAhead );
	const Vector vecRise( 0, 0, clamp( flUp, -kFeel, kFeel ) );
	Vector vecStep = vecAhead * MIN( flAway, kFeel );
	if ( flAway < 8.0f )
	{
		if ( fabsf( flUp ) < 8.0f )
			return;
		vecAhead.Init( 1, 0, 0 );
		vecStep = vecRise;
	}
	const bool bRock = gpGlobals->curtime < m_flOnRock;
	const bool bClear = Dyna_CanSwim( pBot, vecFeet, vecFeet + vecStep + ( ( flAway < 8.0f ) ? vec3_origin : vecRise ), bRock );
	if ( bClear && m_flOnStop < kCaughtOnRock )
		return;

	const Vector vecSide( -vecAhead.y, vecAhead.x, 0 );
	const int nTries = ARRAYSIZE( flFar ) * ARRAYSIZE( nWays );
	for ( int i = bClear ? RandomInt( 0, nTries / 2 ) : -1; i < nTries; i++ )
	{
		// up or down to where it wants to be is the first try
		Vector vecShift( 0, 0, flUp );
		if ( i < 0 && ( flAway < 8.0f || fabsf( flUp ) < 8.0f ) )
			continue;
		if ( i >= 0 )
		{
			const int *pWay = nWays[i % ARRAYSIZE( nWays )];
			vecShift = ( vecSide * pWay[0] + Vector( 0, 0, pWay[1] ) ) * flFar[i / ARRAYSIZE( nWays )];
			if ( vecShift.z > 0.0f && !g_Dynamesh.SwimsAt( vecFeet + vecShift ) )
				continue;
		}
		const Vector vecThere = vecFeet + vecShift;
		if ( !Dyna_CanSwim( pBot, vecFeet, vecThere, bRock ) || !Dyna_CanSwim( pBot, vecThere, vecThere + vecStep, bRock ) )
			continue;
		m_vecDetour[1] = vecThere;
		m_vecDetour[0] = vecThere + vecStep;
		m_nDetour = 2;
		m_flDetour = gpGlobals->curtime + 0.4f + ( vecShift.Length() + vecStep.Length() ) / 100.0f;
		return;
	}
}

bool CDynameshRoute::SwimAround( CBasePlayer *pBot, DynaSteer_t &steer )
{
	if ( m_nDetour > 0 )
	{
		const Vector vecLeft = m_vecDetour[m_nDetour - 1] - pBot->GetAbsOrigin();
		if ( gpGlobals->curtime > m_flDetour )
			m_nDetour = 0;
		else if ( vecLeft.Length2D() < 8.0f && fabsf( vecLeft.z ) < 8.0f )
			m_nDetour--;
	}
	if ( !m_nDetour && ( m_flOnStop > kHeldUnder || gpGlobals->curtime < m_flOnRock ) && gpGlobals->curtime >= m_flNextFeel )
	{
		m_flNextFeel = gpGlobals->curtime + 0.1f;
		FindDetour( pBot, steer );
	}
	if ( !m_nDetour )
		return false;

	steer.m_vecTarget = m_vecDetour[m_nDetour - 1];
	steer.m_flSwimZ = steer.m_vecTarget.z;
	steer.m_flSpeed = 1.0f;
	return true;
}

bool CDynameshRoute::IsGoalBelow( void )
{
	if ( gpGlobals->curtime < m_flNextGoalLook )
		return m_bGoalBelow;
	m_flNextGoalLook = gpGlobals->curtime + 0.2f;
	m_bGoalBelow = false;
	if ( m_Stops.Count() )
	{
		const DynaStop_t &last = m_Stops.Tail();
		m_bGoalBelow = last.m_bSwims && m_vecGoal.z < last.m_vecPos.z - kFarDown && ( m_vecGoal - last.m_vecPos ).Length2D() < 48.0f &&
			g_Dynamesh.BottomOf( last.m_vecPos ) < m_vecGoal.z + kWrongFloor;
	}
	return m_bGoalBelow;
}

void CDynameshRoute::SteerSwim( CBasePlayer *pBot, const DynaStop_t &stop, DynaSteer_t &steer )
{
	const Vector vecFeet = pBot->GetAbsOrigin();
	const float flTall = g_Dynamesh.Mover().m_flHeight, flWaist = flTall * 0.5f;
	steer.m_vecTarget = stop.m_vecPos;
	if ( ( pBot->GetFlags() & FL_ONGROUND ) && pBot->GetWaterLevel() < WL_Waist )
	{
		// already on something that floats, next to a higher one
		const float flUp = stop.m_flOverZ - vecFeet.z;
		steer.m_bJump = flUp > g_Dynamesh.Mover().m_flStep && flUp < g_Dynamesh.Mover().m_flJump && ( stop.m_vecPos - vecFeet ).Length2D() < 64.0f;
		return;
	}
	steer.m_bSwim = true;
	steer.m_flSwimZ = stop.m_vecPos.z;

	Vector vecAlong( stop.m_vecPos.x - stop.m_vecTakeOff.x, stop.m_vecPos.y - stop.m_vecTakeOff.y, 0 );
	VectorNormalize( vecAlong );
	const Vector vecToEdge = stop.m_vecTakeOff - vecFeet;
	if ( stop.m_flOverZ > stop.m_vecTakeOff.z + 1.0f )
	{
		// the landing can be off to the side
		if ( fabsf( vecAlong.x ) > fabsf( vecAlong.y ) )
			vecAlong.Init( vecAlong.x > 0.0f ? 1.0f : -1.0f, 0, 0 );
		else
			vecAlong.Init( 0, vecAlong.y > 0.0f ? 1.0f : -1.0f, 0 );

		// too deep, so come up beside it and not under it
		if ( vecFeet.z < stop.m_vecTakeOff.z - flTall * 0.25f )
		{
			trace_t tr;
			UTIL_TraceEntity( pBot, vecFeet, Vector( vecFeet.x, vecFeet.y, stop.m_vecTakeOff.z ), MASK_PLAYERSOLID, pBot, COLLISION_GROUP_PLAYER_MOVEMENT, &tr );
			if ( tr.fraction < 1.0f )
				steer.m_flSwimZ = vecFeet.z;
			else
				steer.m_flSwimZ = stop.m_vecTakeOff.z;
			steer.m_vecTarget = stop.m_vecTakeOff - vecAlong * 16.0f;
			steer.m_flSpeed = clamp( ( steer.m_vecTarget - vecFeet ).Length2D() / 32.0f, 0.05f, 1.0f );
			return;
		}

		// Up onto a ledge. It only gets pushed out if that's higher than its waist, so sink a bit for a low one.
		const float flAside = fabsf( vecToEdge.x * vecAlong.y - vecToEdge.y * vecAlong.x );
		const bool bLow = stop.m_flOverZ - flWaist < stop.m_vecTakeOff.z + 4.0f && ( m_flOnStop < 1.0f || fmodf( m_flOnStop, 1.0f ) < 0.6f );
		if ( flAside > 12.0f && vecToEdge.Dot( vecAlong ) > -8.0f )
			steer.m_vecTarget = stop.m_vecTakeOff;
		else if ( vecToEdge.Dot( vecAlong ) > -24.0f )
			steer.m_vecTarget = stop.m_vecTakeOff + vecAlong * 32.0f;
		steer.m_bJump = !bLow;
		steer.m_flSwimZ = bLow ? MAX( stop.m_flOverZ - flWaist - 6.0f, stop.m_vecTakeOff.z - flTall * ( DYNA_EYES - DYNA_FLOAT ) + 1.0f ) : stop.m_flOverZ;
		steer.m_bDuck = pBot->GetWaterLevel() < WL_Waist && !( pBot->GetFlags() & FL_ONGROUND ) &&
			vecFeet.z < stop.m_flOverZ + 4.0f && stop.m_flOverZ > stop.m_vecTakeOff.z + flTall * DYNA_FLOAT;
		return;
	}

	// down or up to the opening first, then through
	const float flLeft = ( stop.m_vecPos - vecFeet ).Length2D();
	if ( flLeft < 12.0f || ( flLeft < vecToEdge.Length2D() && Dyna_CanSwim( pBot, vecFeet, Vector( vecFeet.x, vecFeet.y, stop.m_vecPos.z ) ) ) )
	{
		steer.m_flSpeed = clamp( flLeft / 16.0f, 0.1f, 1.0f );
		return;
	}
	steer.m_flSwimZ = stop.m_flOverZ;
	steer.m_flSpeed = clamp( flLeft / 32.0f, 0.4f, 1.0f );
	if ( ( vecFeet.z > stop.m_flOverZ + 4.0f || vecFeet.z < stop.m_flOverZ - 8.0f ) && vecToEdge.Dot( vecAlong ) > -12.0f )
	{
		steer.m_vecTarget = stop.m_vecTakeOff;
		steer.m_flSpeed = clamp( vecToEdge.Length2D() / 32.0f, 0.05f, 1.0f );

		// at the surface, moving into the wall gets it pushed up onto that
		if ( stop.m_flOverZ < stop.m_vecTakeOff.z && pBot->GetWaterLevel() < WL_Eyes && vecToEdge.Dot( vecAlong ) < 32.0f )
		{
			steer.m_vecTarget = vecFeet - vecAlong * 16.0f;
			steer.m_flSpeed = 0.3f;
		}
	}
}

// Got pulled in early. Find the exit from here, false if there's none.
bool CDynameshRoute::RideWind( const Vector &vecFeet )
{
	if ( !HasRoute() )
		return false;

	const DynaWind_t *pWind = g_Dynamesh.WindAt( vecFeet );
	int iOut = -1;
	for ( int i = m_iStop; i < m_Stops.Count() && i <= m_iStop + kLookAhead; i++ )
	{
		if ( m_Stops[i].m_nWay == DYNA_WIND && g_Dynamesh.WindAt( m_Stops[i].m_vecLand ) == pWind )
			iOut = i;
	}
	if ( iOut < 0 )
		return g_Dynamesh.FindOpening( vecFeet, m_Stops[m_iStop].m_iSquare, m_Stops[m_iStop] );
	if ( iOut != m_iStop )
	{
		SetStop( iOut );
		m_iAim = iOut;
	}
	return true;
}

// needs the legs up or is it just a gap
bool CDynameshRoute::IsLeap( const DynaStop_t &stop ) const
{
	return stop.m_nWay == DYNA_JUMP && stop.m_flOverZ - stop.m_vecTakeOff.z <= g_Dynamesh.Mover().m_flStep;
}

// tight fit, scraping the wall costs speed. Look for more room to the side.
float CDynameshRoute::FindLeapLine( CBasePlayer *pBot, const DynaStop_t &stop, const Vector &vecAlong ) const
{
	static const float flAside[] = { 0, 2, -2, 4, -4, 6, -6, 9, -9 };

	const float flStep = g_Dynamesh.Mover().m_flStep;
	const float flHalf = g_Dynamesh.Mover().m_flHalfWidth + 1.5f;
	const Vector vecSide( -vecAlong.y, vecAlong.x, 0 );
	Vector vecStart = stop.m_vecTakeOff - vecAlong * 16.0f;
	Vector vecEnd = stop.m_vecPos;
	vecStart.z = vecEnd.z = MAX( stop.m_vecTakeOff.z, stop.m_vecPos.z ) + flStep;
	for ( int i = 0; i < ARRAYSIZE( flAside ); i++ )
	{
		trace_t tr;
		UTIL_TraceHull( vecStart + vecSide * flAside[i], vecEnd + vecSide * flAside[i], Vector( -flHalf, -flHalf, 0 ), Vector( flHalf, flHalf, g_Dynamesh.Mover().m_flHeight - flStep ),
			MASK_PLAYERSOLID, pBot, COLLISION_GROUP_PLAYER_MOVEMENT, &tr );
		if ( !tr.startsolid && tr.fraction >= 1.0f )
			return flAside[i];
	}
	return 0.0f;
}

// landing might be gone or still moving
bool CDynameshRoute::CanLand( const DynaStop_t &stop )
{
	CBaseEntity *pOnto = NULL;
	const bool bThere = g_Dynamesh.FindLanding( stop.m_vecPos, pOnto );
	m_hOnto = pOnto;
	if ( !bThere || !pOnto )
		return bThere;

	m_vecOnto = pOnto->GetAbsOrigin();
	if ( pOnto->GetAbsVelocity().LengthSqr() < Square( kMoving ) )
		return true;
	HeldUp();
	return false;
}

Vector CDynameshRoute::LandingPlace( const DynaStop_t &stop, float flLater ) const
{
	Vector vecPlace = stop.m_vecPos;
	if ( m_flFurther > 0.0f )
	{
		Vector vecAlong( stop.m_vecPos.x - stop.m_vecTakeOff.x, stop.m_vecPos.y - stop.m_vecTakeOff.y, 0 );
		VectorNormalize( vecAlong );
		vecPlace += vecAlong * m_flFurther;
	}
	CBaseEntity *pOnto = m_hOnto;
	if ( pOnto )
		vecPlace += pOnto->GetAbsOrigin() - m_vecOnto + pOnto->GetAbsVelocity() * flLater;
	return vecPlace;
}

// correct a little in the air
void CDynameshRoute::SteerLanding( CBasePlayer *pBot, const DynaStop_t &stop, DynaSteer_t &steer )
{
	const Vector vecFeet = pBot->GetAbsOrigin();
	const Vector &vecSpeed = pBot->GetAbsVelocity();
	const float flGravity = MAX( 1.0f, g_Dynamesh.Mover().m_flGravity );
	const float flHigh = MAX( 0.0f, vecFeet.z - stop.m_vecPos.z );
	const float flLeft = ( vecSpeed.z + sqrtf( vecSpeed.z * vecSpeed.z + 2.0f * flGravity * flHigh ) ) / flGravity;

	Vector vecOff = LandingPlace( stop, MAX( 0.0f, flLeft ) ) - ( vecFeet + vecSpeed * MAX( 0.0f, flLeft ) );
	vecOff.z = 0.0f;
	if ( m_flLeapLine != FLT_MAX )
	{
		Vector vecAlong( stop.m_vecPos.x - stop.m_vecTakeOff.x, stop.m_vecPos.y - stop.m_vecTakeOff.y, 0 );
		VectorNormalize( vecAlong );
		vecOff += Vector( -vecAlong.y, vecAlong.x, 0 ) * m_flLeapLine;
	}
	Vector vecAhead( stop.m_vecPos.x - vecFeet.x, stop.m_vecPos.y - vecFeet.y, 0 );
	const float flAhead = VectorNormalize( vecAhead );
	steer.m_bFallsShort = stop.m_nWay == DYNA_JUMP && flAhead > kShort && vecSpeed.z < 0.0f && vecOff.Dot( vecAhead ) > kShort;
	const float flOff = VectorNormalize( vecOff );
	steer.m_vecTarget = vecFeet + vecOff * 40.0f;
	steer.m_flSpeed = clamp( flOff / 16.0f, 0.05f, 1.0f );
}

// Take-off speed decides, so back up and take a run at it.
void CDynameshRoute::SteerLeap( CBasePlayer *pBot, const DynaStop_t &stop, DynaSteer_t &steer )
{
	const Vector vecFeet = pBot->GetAbsOrigin();
	const Vector &vecSpeed = pBot->GetAbsVelocity();
	Vector vecAlong( stop.m_vecPos.x - stop.m_vecTakeOff.x, stop.m_vecPos.y - stop.m_vecTakeOff.y, 0 );
	const float flFar = VectorNormalize( vecAlong );
	const float flDown = stop.m_vecTakeOff.z - stop.m_vecPos.z;
	const float flFastest = pBot->MaxSpeed();
	if ( g_Dynamesh.SpeedToLeap( flFar - 8.0f, flDown, true ) > flFastest * 0.95f )
	{
		steer.m_bTooSlow = true;
		steer.m_vecTarget = stop.m_vecTakeOff - vecAlong * 40.0f;
		steer.m_flSpeed = 0.5f;
		if ( m_flOnStop > kTooSlowFor )
			m_bReplan = true;
		return;
	}
	m_bLegsUp = ( g_Dynamesh.SpeedToLeap( flFar, flDown ) > flFastest * 0.75f );
	if ( m_flLeapLine == FLT_MAX )
	{
		m_flLeapLine = FindLeapLine( pBot, stop, vecAlong );

		// land further in if possible
		CBaseEntity *pOnto = NULL;
		for ( m_flFurther = kFurther; m_flFurther > 0.0f; m_flFurther -= 8.0f )
		{
			if ( g_Dynamesh.SpeedToLeap( flFar + m_flFurther, flDown, m_bLegsUp ) < flFastest * 0.75f &&
				 g_Dynamesh.FindLanding( stop.m_vecPos + vecAlong * m_flFurther, pOnto ) )
				break;
		}
	}
	const Vector vecEdge = stop.m_vecTakeOff + Vector( -vecAlong.y, vecAlong.x, 0 ) * m_flLeapLine;
	const Vector vecToEdge = vecEdge - vecFeet;
	const float flAhead = vecToEdge.Dot( vecAlong );
	const float flAside = fabsf( vecToEdge.x * vecAlong.y - vecToEdge.y * vecAlong.x );
	const float flSliding = fabsf( vecSpeed.x * vecAlong.y - vecSpeed.y * vecAlong.x );

	if ( m_flRunUp > 0.0f )
	{
		steer.m_vecTarget = vecEdge - vecAlong * m_flRunUp;
		if ( m_flRunUp <= kShortRunUp )
			steer.m_flSpeed = 0.5f;
		if ( ( steer.m_vecTarget - vecFeet ).Length2D() > 8.0f && m_flOnStop < kStuckHopping * 0.5f )
			return;
		m_flRunUp = 0.0f;
		m_flOnStop = 0.0f;
	}

	// get the speed right before the edge, and only on the line
	steer.m_vecTarget = vecEdge + vecAlong * ( 40.0f - flAhead );
	steer.m_flSpeed = clamp( g_Dynamesh.SpeedToLeap( flFar + m_flFurther, flDown, m_bLegsUp ) * 1.1f / g_Dynamesh.Mover().m_flSpeed, 0.3f, MAX( 1.0f, flFastest / g_Dynamesh.Mover().m_flSpeed ) );
	const float flBrake = MAX( 0.0f, vecSpeed.Dot( vecAlong ) ) * kBraking;
	if ( flAhead < kLastLook + flBrake && !CanLand( stop ) )
	{
		steer.m_vecTarget = vecEdge - vecAlong * 32.0f;
		steer.m_flSpeed = ( flBrake > 6.0f ) ? 1.0f : 0.5f;
		return;
	}

	// too close to the edge to line up, that needs some room
	const bool bLinedUp = flAside < kLeapAside && flSliding < kLeapSliding;
	const bool bTooClose = !bLinedUp && m_nRunUps < kMostRunUps && flAhead < kLineUp + flBrake;
	if ( ( flAhead >= kEdge && !bTooClose ) || fabsf( vecFeet.z - stop.m_vecTakeOff.z ) > 24.0f )
	{
		if ( !bLinedUp )
		{
			steer.m_vecTarget = vecEdge + vecAlong * MIN( 16.0f - flAhead, 0.0f );
			steer.m_flSpeed = MIN( steer.m_flSpeed, 0.4f );
		}
		if ( m_flOnStop > kCaught )
			steer.m_vecTarget = SlipPast( pBot, vecFeet, steer.m_vecTarget );
		return;
	}

	const float flNeed = MIN( g_Dynamesh.SpeedToLeap( flFar - 8.0f, flDown, m_bLegsUp ), flFastest * 0.9f );
	if ( bLinedUp && vecSpeed.Dot( vecAlong ) > flNeed )
	{
		steer.m_bJump = true;
		return;
	}

	// there's still some floor left to speed up on
	if ( bLinedUp && flAhead > -kEdge && vecSpeed.Dot( vecAlong ) > flNeed * 0.5f )
		return;

	if ( m_nRunUps < kMostRunUps )
	{
		m_nRunUps++;
		const int iSquare = g_Dynamesh.NearestSquare( vecFeet, 32.0f );
		for ( float flBack = ( flNeed > kLongLeap ) ? 72.0f : 56.0f; iSquare >= 0 && flBack > 20.0f; flBack -= 16.0f )
		{
			if ( !g_Dynamesh.CanWalkStraight( iSquare, vecFeet, vecEdge - vecAlong * flBack ) )
				continue;
			m_flRunUp = flBack;
			steer.m_vecTarget = vecEdge - vecAlong * flBack;
			steer.m_flSpeed = 1.0f;
			return;
		}
	}

	// not enough run-up, find another way
	if ( vecSpeed.Dot( vecAlong ) < g_Dynamesh.SpeedToLeap( flFar - 16.0f, flDown, true ) )
	{
		if ( m_nRunUps < kMostRunUps + kMostShortOnes )
		{
			m_nRunUps++;
			m_flRunUp = kShortRunUp;
		}
		steer.m_vecTarget = vecEdge - vecAlong * kShortRunUp;
		steer.m_flSpeed = 0.5f;
		if ( m_flOnStop > kTooSlowFor && !m_bReplan )
			GiveUpOnStop();
		return;
	}
	if ( flAside > 14.0f || flSliding > kSliding )
	{
		steer.m_vecTarget = vecEdge - vecAlong * 8.0f;
		steer.m_flSpeed = 0.5f;
		return;
	}
	steer.m_vecTarget = stop.m_vecPos + vecAlong * 8.0f;
	if ( m_flOnStop > kCaught && m_flOnStop < kStuckHopping * 0.5f )
	{
		steer.m_vecTarget = SlipPast( pBot, vecFeet, steer.m_vecTarget );
		return;
	}
	steer.m_bJump = true;
}

// just walking the right way slides over the edge
void CDynameshRoute::HoldSpeed( CBasePlayer *pBot, DynaSteer_t &steer ) const
{
	const Vector vecFeet = pBot->GetAbsOrigin();
	const float flMost = g_Dynamesh.Mover().m_flSpeed;
	Vector vecWish = steer.m_vecTarget - vecFeet;
	vecWish.z = 0.0f;
	VectorNormalize( vecWish );
	vecWish *= steer.m_flSpeed * flMost;
	Vector vecOff = vecWish - pBot->GetAbsVelocity();
	vecOff.z = 0.0f;
	if ( vecOff.Length() < kOffSpeed )
		return;

	vecWish += vecOff * kCorrecting;
	const float flSpeed = VectorNormalize( vecWish ) / flMost;
	steer.m_vecTarget = vecFeet + vecWish * 32.0f;
	steer.m_flSpeed = MIN( flSpeed, MAX( 1.0f, steer.m_flSpeed ) );
}

bool CDynameshRoute::Follow( CBasePlayer *pBot, const Vector &vecGoal, DynaSteer_t &steer )
{
	if ( !g_Dynamesh.IsActive() )
	{
		Clear();
		return false;
	}

	const float flNow = gpGlobals->curtime;
	const bool bClimbing = ( pBot->GetMoveType() == MOVETYPE_LADDER );
	const bool bSwims = !bClimbing && pBot->GetWaterLevel() >= WL_Waist;
	if ( bSwims )
		KeepOutOfRock( pBot );
	const Vector vecFeet = pBot->GetAbsOrigin();
	const bool bOnGround = bSwims || ( pBot->GetFlags() & FL_ONGROUND );

	// was busy with something else
	const float flPassed = flNow - m_flLastFollow;
	if ( flPassed > 0.5f || flPassed < 0.0f )
		HeldUp();
	m_flLastFollow = flNow;
	m_vecGoal = vecGoal;

	const bool bAloft = !bOnGround && !bClimbing && g_Dynamesh.IsAloft( vecFeet );
	const bool bLost = bAloft && !RideWind( vecFeet );

	// jumping along the way
	Vector vecOver = vecFeet;
	if ( !bOnGround && !bClimbing && !bAloft && HasRoute() && m_Stops[m_iStop].m_nWay == DYNA_WALK )
		vecOver.z = g_Dynamesh.GroundUnder( vecFeet );

	if ( !bClimbing && !bAloft )
		Advance( vecOver, bOnGround, bSwims );

	// wedged between rocks counts as in the air
	if ( bOnGround || bClimbing || flPassed > 0.5f || flPassed < 0.0f || pBot->GetAbsVelocity().LengthSqr() > Square( 40.0f ) || ( HasRoute() && m_Stops[m_iStop].m_nWay == DYNA_WIND ) )
		m_flOnGround = flNow;
	const bool bSettled = bOnGround || ( flNow - m_flOnGround > kWedged );

	// fell off
	if ( HasRoute() && bSettled && !m_bReplan && m_Stops[m_iStop].m_nWay == DYNA_JUMP &&
		 vecFeet.z < MIN( m_Stops[m_iStop].m_vecTakeOff.z, m_Stops[m_iStop].m_vecPos.z ) - kFellShort )
		GiveUpOnStop();

	steer.m_vecTarget = vecGoal;
	steer.m_vecLook = vecGoal;
	steer.m_vecLadderEnd = vecGoal;
	steer.m_vecLadderOff = vecGoal;
	steer.m_pDoor = NULL;
	steer.m_flStuck = 0.0f;
	steer.m_flSpeed = 1.0f;
	steer.m_bJump = steer.m_bDuck = steer.m_bLadder = steer.m_bLadderJump = steer.m_bExact = steer.m_bArrived = steer.m_bFloating = steer.m_bWaits = steer.m_bSwim = steer.m_bFallsShort = steer.m_bTooSlow = steer.m_bNearGap = false;
	steer.m_flSwimZ = vecFeet.z;

	// in an updraft with no way out, wait for an answer or take the closest
	DynaStop_t out;
	if ( bLost && g_Dynamesh.FindOpening( vecFeet, -1, out ) )
	{
		if ( !m_bWaiting && flNow >= m_flNextAsk )
			Ask( out.m_vecPos, vecGoal );
		SteerWind( pBot, out, steer, m_bWaiting );
		steer.m_vecLook = out.m_vecPos;
		return true;
	}

	if ( !bSwims || pBot->GetWaterLevel() < WL_Eyes )
		m_bGasps = false;
	else if ( pBot->PlayerDrownTime() < flNow + kGasp )
		m_bGasps = true;

	const float flGoalMoved = vecGoal.DistTo( m_vecPlannedGoal );
	const bool bBelow = bSwims && IsGoalBelow();
	const bool bAtEnd = m_Stops.Count() && !HasRoute() && !m_bReplan && flGoalMoved < 48.0f
		&& ( bBelow ? ( m_Stops.Tail().m_vecPos - vecOver ).Length2DSqr() : m_Stops.Tail().m_vecPos.DistToSqr( vecOver ) ) < Square( 72.0f );

	if ( HasRoute() && !m_bReplan && flNow >= m_flNextCheck )
	{
		m_flNextCheck = flNow + 0.25f;
		m_bReplan = !StillGood( vecFeet );
		if ( !m_bReplan )
			LookOverhead();
	}

	const bool bNewGoal = flGoalMoved > 300.0f && flNow > m_flPlanned + 0.2f && ( m_bFailed || flGoalMoved > 0.5f * DistanceLeft( vecFeet ) );
	if ( !m_bWaiting && ( flNow >= m_flNextAsk || bNewGoal ) && bSettled )
	{
		bool bAsk = m_bReplan || ( !HasRoute() && !bAtEnd ) || ( m_bGasps ? !m_bForAir || !HasRoute() : m_bForAir && pBot->GetWaterLevel() < WL_Eyes );
		if ( !bAsk && flGoalMoved > 48.0f )
			bAsk = ( flGoalMoved > 0.15f * DistanceLeft( vecFeet ) );
		if ( !bAsk && m_bPartial )
			bAsk = ( flNow > m_flPlanned + 3.0f * ( m_nPartials + 1 ) || m_nWindSeen != g_Dynamesh.WindStamp() || ( m_bPlannedEarly && g_Dynamesh.IsComplete() ) );
		if ( bAsk )
		{
			Vector vecFrom = vecFeet;
			if ( !bOnGround && !bClimbing )
				vecFrom.z = g_Dynamesh.GroundUnder( vecFeet - Vector( 0, 0, 8.0f ) );
			Ask( vecFrom, vecGoal );
		}
	}

	if ( bAtEnd && m_bGasps )
	{
		steer.m_bSwim = true;
		steer.m_flSwimZ = m_Stops.Tail().m_vecPos.z;
		return true;
	}
	if ( bAtEnd && bBelow && m_flOnStop < kCaught * 4.0f )
	{
		// dive for it
		const float flDown = fabsf( vecFeet.z - vecGoal.z );
		if ( flDown > kFarDown )
		{
			m_flOnStop = ( flDown < m_flNearest - 2.0f ) ? 0.0f : m_flOnStop + MAX( flPassed, 0.0f );
			m_flNearest = MIN( m_flNearest, flDown );
			steer.m_bSwim = true;
			steer.m_flSwimZ = vecGoal.z;
			return true;
		}
	}
	if ( bAtEnd )
	{
		steer.m_bArrived = true;
		return true;
	}
	if ( !HasRoute() )
	{
		// the goal went a bit further, the next route is on its way
		const float flLeft = ( vecGoal - vecFeet ).Length2D();
		if ( !bOnGround || bClimbing || bSwims || m_bFailed || flLeft > kLastBit || fabsf( vecGoal.z - vecFeet.z ) > 48.0f )
			return false;
		const int iHere = g_Dynamesh.NearestSquare( vecFeet, 32.0f, 24.0f, 40.0f );
		return iHere >= 0 && g_Dynamesh.CanWalkStraight( iHere, vecFeet, vecGoal );
	}

	const DynaStop_t &stop = m_Stops[m_iStop];
	if ( m_flNearest == FLT_MAX && fabsf( flNow - m_flTried ) < kSameTry && stop.m_vecPos == m_vecTried && vecFeet.DistToSqr( m_vecTriedFrom ) < Square( 64.0f ) )
	{
		m_flNearest = m_flTriedNearest;
		m_flOnStop = m_flTriedFor;
		m_nRunUps = m_nTriedRunUps;
	}
	if ( ( bOnGround || bClimbing ) && !m_bPartial && !g_Dynamesh.IsBadGround( m_Stops[MAX( m_iStop - 1, 0 )] ) )
	{
		m_LastFrom = m_Stops[MAX( m_iStop - 1, 0 )];
		m_LastTo = stop;
		m_flLastGood = flNow;
	}
	m_iLooked = MAX( m_iLooked, m_iStop );
	if ( m_iLooked < m_Stops.Count() && m_iLooked < m_iStop + 6 )
		g_Dynamesh.KeepOffBrink( m_Stops[m_iLooked++] );

	if ( bSwims )
	{
		steer.m_bSwim = true;
		steer.m_flSwimZ = ( stop.m_nWay == DYNA_LADDER ) ? stop.m_vecTakeOff.z : SwimHeight( vecFeet );
	}
	if ( stop.m_nWay == DYNA_WALK )
	{
		PickAim( vecOver, bSwims );
		steer.m_vecTarget = m_Stops[m_iAim].m_vecPos;
		if ( !( bSwims && SwimAround( pBot, steer ) ) && m_flOnStop > kCaught )
			steer.m_vecTarget = SlipPast( pBot, vecFeet, stop.m_vecPos );

		// slow down for corners at a gap
		if ( m_iAim + 1 < m_Stops.Count() && IsLeap( m_Stops[m_iAim + 1] ) )
		{
			Vector vecAlong = m_Stops[m_iAim + 1].m_vecPos - m_Stops[m_iAim + 1].m_vecTakeOff;
			Vector vecThere = m_Stops[m_iAim].m_vecPos - vecFeet;
			vecAlong.z = vecThere.z = 0.0f;
			VectorNormalize( vecAlong );
			const float flApart = VectorNormalize( vecThere );
			if ( flApart < 64.0f && vecThere.Dot( vecAlong ) < 0.95f )
				steer.m_flSpeed = clamp( flApart / 64.0f, 0.35f, 1.0f );
		}
		for ( int i = m_iAim; i < m_Stops.Count(); i++ )
		{
			steer.m_vecLook = m_Stops[i].m_vecPos;
			if ( steer.m_vecLook.AsVector2D().DistToSqr( vecFeet.AsVector2D() ) > Square( 150.0f ) )
				break;
		}
		steer.m_bDuck = IsLowAhead( vecFeet ) || ( m_iStop > 0 && m_Stops[m_iStop - 1].m_bCrouch );
	}
	else
	{
		SteerHop( pBot, stop, steer );
		steer.m_vecLook = stop.m_vecPos;
		if ( steer.m_bSwim && stop.m_nWay == DYNA_SWIM && stop.m_flOverZ <= stop.m_vecTakeOff.z + 1.0f )
			SwimAround( pBot, steer );
	}

	// walk next to deadly drops, unless there's a jump coming up
	for ( int i = MAX( m_iStop - 1, 0 ); bOnGround && stop.m_nWay == DYNA_WALK && i < m_Stops.Count() && i < m_iStop + 3; i++ )
	{
		if ( i > m_iStop && m_Stops[i].m_nWay != DYNA_WALK )
			break;
		if ( m_Stops[i].m_bBrink && !g_Dynamesh.IsBlown( m_Stops[i] ) )
		{
			steer.m_flSpeed = MIN( steer.m_flSpeed, kBrinkSpeed );
			steer.m_bExact = true;
			break;
		}
	}

	for ( int i = m_iStop; i < m_Stops.Count() && i <= m_iStop + 2; i++ )
	{
		if ( m_Stops[i].m_bBrink || ( IsLeap( m_Stops[i] ) && ( m_Stops[i].m_vecTakeOff - vecFeet ).Length2D() < kNearGap ) )
			steer.m_bNearGap = true;
	}
	if ( steer.m_bNearGap && steer.m_bExact && bOnGround && !bSwims && !steer.m_bJump && !steer.m_bLadder )
		HoldSpeed( pBot, steer );

	const float flApart = bClimbing ? vecFeet.DistTo( stop.m_vecLand ) : vecFeet.DistTo( stop.m_vecPos );

	// slow before an updraft or a ledge in front of one
	for ( int i = m_iStop + 1; i < m_Stops.Count() && i <= m_iStop + 10; i++ )
	{
		if ( m_Stops[i].m_nWay == DYNA_WIND )
		{
			steer.m_flSpeed = MIN( steer.m_flSpeed, clamp( ( m_Stops[i - 1].m_vecPos - vecFeet ).Length2D() / 96.0f, 0.25f, 1.0f ) );

			// no way to stop after this ledge, so wait up here
			if ( bOnGround && ( m_Stops[i].m_vecTakeOff - vecFeet ).Length2D() < kQueueUp && IsNotMyTurn( g_Dynamesh.IsWindTaken( pBot, m_Stops[i].m_vecTakeOff ), kMyTurn ) )
			{
				steer.m_vecTarget = vecFeet;
				steer.m_flSpeed = 0.0f;
				steer.m_bJump = false;
				steer.m_bExact = true;
				HeldUp();
				return true;
			}
			break;
		}
	}

	if ( flApart < m_flNearest - 2.0f )
	{
		m_flNearest = flApart;
		m_flOnStop = 0.0f;
	}
	else if ( flPassed <= 0.5f && ( bSettled || stop.m_nWay != DYNA_WALK || pBot->GetAbsVelocity().Length2D() < kMoving ) )
	{
		m_flOnStop += flPassed;
		float flMost = kStuckHopping;
		if ( bClimbing || stop.m_nWay == DYNA_LADDER || stop.m_nWay == DYNA_SWIM )
			flMost = ( stop.m_nWay == DYNA_SWIM && stop.m_flOverZ > stop.m_vecTakeOff.z + 1.0f ) ? kStuckInWater : kStuckClimbing;
		else if ( stop.m_nWay == DYNA_DOOR )
			flMost = kStuckAtDoor;
		else if ( stop.m_nWay == DYNA_WALK )
			flMost = bSwims ? kStuckInWater : kStuckWalking;
		else if ( steer.m_bFloating )
			flMost = kStuckFloating;
		steer.m_flStuck = m_flOnStop;
		m_vecTried = stop.m_vecPos;
		m_vecTriedFrom = vecFeet;
		m_flTried = flNow;
		m_flTriedFor = m_flOnStop;
		m_flTriedNearest = m_flNearest;
		m_nTriedRunUps = m_nRunUps;
		if ( m_flOnStop > flMost )
			GiveUpOnStop();
	}

	// a crate that bobs changes the mesh all the time, and every new route starts that count over
	CBaseEntity *pOn = pBot->GetGroundEntity();
	if ( ( pOn && pOn->GetMoveType() != MOVETYPE_VPHYSICS ) || bSwims || bClimbing || flPassed > 0.5f || flPassed < 0.0f || steer.m_bWaits || steer.m_flSpeed < 0.3f || vecFeet.DistToSqr( m_vecAfloat ) > Square( 16.0f ) )
	{
		m_vecAfloat = vecFeet;
		m_flAfloat = flNow;
	}
	steer.m_flStuck = MAX( steer.m_flStuck, flNow - m_flAfloat );
	return true;
}
