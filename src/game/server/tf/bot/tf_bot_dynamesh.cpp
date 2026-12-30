#include "cbase.h"
#include "tf_bot.h"
#include "dynamesh/dynamesh.h"
#include "NextBot/Path/NextBotPathFollow.h"
#include "igamesystem.h"
#include "GameEventListener.h"
#include "movevars_shared.h"
#include "doors.h"
#include "triggers.h"
#include "filters.h"
#include "func_respawnroom.h"
#include "trigger_area_capture.h"
#include "tf_gamerules.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

ConVar tf_bot_use_dynamesh( "tf_bot_use_dynamesh", "1", FCVAR_NONE, "1 = bots find their way with Dynamesh, 0 = with the map's navmesh. The robots in Mann vs. Machine always use the navmesh." );
ConVar tf_bot_dynamesh_variety( "tf_bot_dynamesh_variety", "1", FCVAR_NONE, "How far bots go out of their way to not all take the same route. 0 = always the shortest one." );

static const float kJumpSpeed = 289.0f;
static const float kSlowestClass = 230.0f;
static const float kLowOnAir = 5.0f;
static const float kFastestClass = 400.0f;
static const float kSafeFallSpeed = 650.0f;
static const float kMostDrop = 700.0f;

enum
{
	OPENS_FOR_RED	= 1,
	OPENS_FOR_BLUE	= 2,
};

static int OpensForTeam( int nTeam )
{
	return ( nTeam == TF_TEAM_RED ) ? OPENS_FOR_RED : ( nTeam == TF_TEAM_BLUE ) ? OPENS_FOR_BLUE : 0;
}

class CTFDynameshHost : public CAutoGameSystem, public CGameEventListener, public IDynameshHost
{
public:
	CTFDynameshHost() : CAutoGameSystem( "CTFDynameshHost" ) {}

	virtual bool	Init( void );
	virtual void	Shutdown( void )					{ StopListeningForAllEvents(); }
	virtual void	LevelInitPreEntity( void );
	virtual void	LevelShutdownPostEntity( void );
	virtual void	FireGameEvent( IGameEvent *event );

	virtual bool	IsBot( CBasePlayer *pPlayer );
	virtual bool	CanOpen( CBaseEntity *pEntity )		{ return false; }
	virtual bool	CanShove( CBaseEntity *pEntity )	{ return false; }
	virtual bool	GivesWay( CBaseEntity *pEntity );
	virtual unsigned int	SolidMask( CBasePlayer *pBot )	{ return MASK_PLAYERSOLID | ( ( pBot->GetTeamNumber() == TF_TEAM_RED ) ? CONTENTS_BLUETEAM : CONTENTS_REDTEAM ); }
	virtual void	GetMover( CBasePlayer *pBot, DynaMover_t &mover );
	virtual void	StartTasting( const DynaRider_t &rider );
	virtual int		KindOf( const Vector &vecPos );
	virtual bool	IsBeforeStart( void )				{ return TFGameRules() && TFGameRules()->State_Get() == GR_STATE_PREROUND; }
	virtual void	ListPerches( CUtlVector< DynaPerch_t > &perches );
	virtual float	TasteOf( const DynaRider_t &rider, int iSquare, unsigned short nSerial, const Vector &vecPos );

	int				OpensFor( CBaseEntity *pEntity );

private:
	struct Door_t
	{
		EHANDLE			m_hDoor;
		int				m_nOpensFor;
		float			m_flNextLook;
	};
	struct Box_t
	{
		CHandle< CFuncRespawnRoom >	m_hRoom;
		Vector			m_vecMins, m_vecMaxs;
	};
	struct Area_t
	{
		CTFNavArea		*m_pArea;
		Vector			m_vecPos;
		bool			m_bKnown;
	};

	void			Forget( void );
	int				LookAtDoor( CBaseEntity *pDoor );
	CTFNavArea		*AreaAt( int iSquare, const Vector &vecPos );

	CUtlVector< Door_t >	m_Doors;
	CUtlVector< EHANDLE >	m_Triggers;
	float					m_flNextTriggers;

	CUtlVector< Area_t >	m_Areas;
	int						m_nNavAreas;

	CUtlVector< Box_t >		m_Forbidden;
	CHandle< CTFBot >		m_hBot;
};

static CTFDynameshHost s_Host;


bool CTFDynameshHost::Init( void )
{
	Forget();
	Dynamesh_SetHost( this );
	ListenForGameEvent( "teamplay_round_start" );
	return true;
}

void CTFDynameshHost::FireGameEvent( IGameEvent *event )
{
	Forget();
	Dynamesh_Rebuild();
}

void CTFDynameshHost::LevelInitPreEntity( void )
{
	Forget();
}

void CTFDynameshHost::LevelShutdownPostEntity( void )
{
	Forget();
}

void CTFDynameshHost::Forget( void )
{
	m_Doors.Purge();
	m_Triggers.Purge();
	m_Areas.Purge();
	m_Forbidden.Purge();
	m_flNextTriggers = 0.0f;
	m_nNavAreas = 0;
	m_hBot = NULL;
}

bool CTFDynameshHost::IsBot( CBasePlayer *pPlayer )
{
	CTFBot *pBot = ToTFBot( pPlayer );
	return pBot && pBot->UsesDynamesh();
}

void CTFDynameshHost::GetMover( CBasePlayer *pBot, DynaMover_t &mover )
{
	const float flGravity = MAX( 1.0f, sv_gravity.GetFloat() );
	mover.m_flHalfWidth = VEC_HULL_MAX.x - 0.5f;
	mover.m_flHeight = VEC_HULL_MAX.z;
	mover.m_flDuckHeight = VEC_DUCK_HULL_MAX.z;
	mover.m_flDuckLift = mover.m_flHeight - mover.m_flDuckHeight;
	mover.m_flStep = sv_stepsize.GetFloat();
	mover.m_flGravity = flGravity;
	mover.m_flJump = Square( kJumpSpeed ) / ( 2.0f * flGravity ) - 4.0f;
	mover.m_flSpeed = kSlowestClass;
	mover.m_flFastest = kFastestClass;
	mover.m_flSafeDrop = Square( kSafeFallSpeed ) / ( 2.0f * flGravity ) - 8.0f;
	mover.m_flMostDrop = MAX( kMostDrop, mover.m_flSafeDrop );
}

int CTFDynameshHost::LookAtDoor( CBaseEntity *pDoor )
{
	// lying flat = lift or hatch. Diagonal doors have wide boxes.
	const Vector vecSize = pDoor->CollisionProp()->OBBSize();
	if ( vecSize.z <= 0.5f * MIN( vecSize.x, vecSize.y ) )
		return 0;

	if ( gpGlobals->curtime >= m_flNextTriggers )
	{
		m_flNextTriggers = gpGlobals->curtime + 5.0f;
		m_Triggers.RemoveAll();
		CBaseEntity *pTrigger = NULL;
		while ( ( pTrigger = gEntList.FindEntityByClassname( pTrigger, "trigger_multiple" ) ) != NULL )
			m_Triggers.AddToTail( pTrigger );
	}

	// all the way from closed to open
	const CBaseToggle *pToggle = static_cast< CBaseDoor * >( pDoor );
	const Vector vecStops[2] = { pToggle->m_vecPosition1 - pDoor->GetLocalOrigin(), pToggle->m_vecPosition2 - pDoor->GetLocalOrigin() };
	Extent door;
	door.Init( pDoor );
	const Extent now = door;
	for ( int i = 0; i < ARRAYSIZE( vecStops ) && !FClassnameIs( pDoor, "func_door_rotating" ); i++ )
	{
		VectorMin( door.lo, now.lo + vecStops[i], door.lo );
		VectorMax( door.hi, now.hi + vecStops[i], door.hi );
	}
	int nOpensFor = 0;
	FOR_EACH_VEC( m_Triggers, i )
	{
		CBaseTrigger *pTrigger = static_cast< CBaseTrigger * >( m_Triggers[i].Get() );
		if ( !pTrigger || pTrigger->m_bDisabled )
			continue;

		Extent trigger;
		trigger.Init( pTrigger );
		if ( !trigger.IsOverlapping( door ) )
			continue;

		CBaseEntity *pFilter = pTrigger->m_hFilter.Get();
		const int nTeam = ( pFilter && FClassnameIs( pFilter, "filter_activator_tfteam" ) ) ? OpensForTeam( pFilter->GetTeamNumber() ) : 0;
		nOpensFor |= nTeam ? nTeam : ( OPENS_FOR_RED | OPENS_FOR_BLUE );
	}
	return nOpensFor;
}

int CTFDynameshHost::OpensFor( CBaseEntity *pEntity )
{
	CBaseDoor *pDoor = NULL;
	for ( CBaseEntity *pPart = pEntity; pPart && !pDoor; pPart = pPart->GetMoveParent() )
		pDoor = dynamic_cast< CBaseDoor * >( pPart );
	if ( !pDoor )
		return 0;

	int iDoor = m_Doors.Count() - 1;
	while ( iDoor >= 0 && m_Doors[iDoor].m_hDoor.Get() != pDoor )
	{
		if ( !m_Doors[iDoor].m_hDoor.Get() )
			m_Doors.FastRemove( iDoor );
		iDoor--;
	}
	if ( iDoor < 0 )
	{
		iDoor = m_Doors.AddToTail();
		m_Doors[iDoor].m_hDoor = pDoor;
		m_Doors[iDoor].m_flNextLook = 0.0f;
	}

	Door_t &door = m_Doors[iDoor];
	if ( gpGlobals->curtime >= door.m_flNextLook )
	{
		door.m_flNextLook = gpGlobals->curtime + RandomFloat( 0.4f, 0.6f );
		door.m_nOpensFor = LookAtDoor( pDoor );
	}
	return door.m_nOpensFor;
}

bool CTFDynameshHost::GivesWay( CBaseEntity *pEntity )
{
	return OpensFor( pEntity ) != 0 || IDynameshHost::GivesWay( pEntity );
}

// spawn rooms and capture zones shouldn't share areas with what's around them
int CTFDynameshHost::KindOf( const Vector &vecPos )
{
	const Vector vecMiddle = vecPos + Vector( 0, 0, 36 );
	int nKind = 0;
	for ( int i = 0; i < IFuncRespawnRoomAutoList::AutoList().Count(); i++ )
	{
		CFuncRespawnRoom *pRoom = static_cast< CFuncRespawnRoom * >( IFuncRespawnRoomAutoList::AutoList()[i] );
		if ( pRoom->PointIsWithin( vecMiddle ) )
			nKind = i + 1;
	}
	for ( int i = 0; i < ITriggerAreaCaptureAutoList::AutoList().Count(); i++ )
	{
		CTriggerAreaCapture *pZone = static_cast< CTriggerAreaCapture * >( ITriggerAreaCaptureAutoList::AutoList()[i] );
		if ( pZone->PointIsWithin( vecMiddle ) )
			nKind = 1000 + i;
	}
	return nKind;
}

void CTFDynameshHost::ListPerches( CUtlVector< DynaPerch_t > &perches )
{
	for ( int i = 0; i < IBaseObjectAutoList::AutoList().Count(); i++ )
	{
		CBaseObject *pObject = static_cast< CBaseObject * >( IBaseObjectAutoList::AutoList()[i] );
		CTFBot *pOwner = ToTFBot( pObject->GetOwner() );
		if ( pObject->GetType() != OBJ_SENTRYGUN || !pOwner || !pOwner->UsesDynamesh() || pObject->IsPlacing() || pObject->IsCarried() || pObject->IsDying() )
			continue;

		DynaPerch_t &perch = perches[perches.AddToTail()];
		perch.m_hEntity = pObject;
		perch.m_iPlayer = pOwner->entindex();
		pObject->CollisionProp()->WorldSpaceAABB( &perch.m_vecMins, &perch.m_vecMaxs );
	}
}

void CTFDynameshHost::StartTasting( const DynaRider_t &rider )
{
	m_hBot = ToTFBot( UTIL_PlayerByIndex( rider.m_iPlayer ) );
	m_Forbidden.RemoveAll();

	const int nMine = OpensForTeam( rider.m_nTeam );
	FOR_EACH_VEC( m_Doors, i )
	{
		CBaseEntity *pDoor = m_Doors[i].m_hDoor.Get();
		if ( pDoor && m_Doors[i].m_nOpensFor && !( m_Doors[i].m_nOpensFor & nMine ) )
		{
			Box_t &box = m_Forbidden[m_Forbidden.AddToTail()];
			pDoor->CollisionProp()->WorldSpaceAABB( &box.m_vecMins, &box.m_vecMaxs );
		}
	}

	if ( TheNavAreas.Count() != m_nNavAreas )
	{
		m_nNavAreas = TheNavAreas.Count();
		m_Areas.RemoveAll();
	}
	if ( TFGameRules()->RoundHasBeenWon() )
		return;

	for ( int i = 0; i < IFuncRespawnRoomAutoList::AutoList().Count(); i++ )
	{
		CFuncRespawnRoom *pRoom = static_cast< CFuncRespawnRoom * >( IFuncRespawnRoomAutoList::AutoList()[i] );
		if ( !pRoom->GetActive() || pRoom->m_bDisabled || pRoom->HasEnabledSpawn( rider.m_nTeam ) )
			continue;
		if ( m_hBot && pRoom->PointIsWithin( m_hBot->WorldSpaceCenter() ) )
			continue;
		Box_t &box = m_Forbidden[m_Forbidden.AddToTail()];
		box.m_hRoom = pRoom;
		pRoom->CollisionProp()->WorldSpaceAABB( &box.m_vecMins, &box.m_vecMaxs );
	}
}

CTFNavArea *CTFDynameshHost::AreaAt( int iSquare, const Vector &vecPos )
{
	if ( !m_nNavAreas )
		return NULL;

	if ( iSquare >= m_Areas.Count() )
	{
		const int nBefore = m_Areas.Count();
		m_Areas.AddMultipleToTail( iSquare + 4096 - nBefore );
		memset( &m_Areas[nBefore], 0, sizeof( Area_t ) * ( m_Areas.Count() - nBefore ) );
	}

	Area_t &area = m_Areas[iSquare];
	if ( !area.m_bKnown || area.m_vecPos != vecPos )
	{
		area.m_bKnown = true;
		area.m_vecPos = vecPos;
		area.m_pArea = static_cast< CTFNavArea * >( TheNavMesh->GetNavArea( vecPos + Vector( 0, 0, 10 ), 80.0f ) );
	}
	return area.m_pArea;
}

// doors and brushes block whole areas for the navmesh, the Dynamesh sees where they really are
static bool IsClosedTo( const CTFNavArea *pArea, int nTeam )
{
	const bool isRed = ( nTeam == TF_TEAM_RED );
	if ( pArea->HasAttributeTF( isRed ? TF_NAV_SPAWN_ROOM_BLUE : TF_NAV_SPAWN_ROOM_RED ) && ( !TFGameRules()->RoundHasBeenWon() || TFGameRules()->GetWinningTeam() != nTeam ) )
		return true;
	if ( pArea->HasAttributeTF( TF_NAV_UNBLOCKABLE ) )
		return false;
	if ( pArea->HasAttributeTF( TF_NAV_BLOCKED ) || pArea->HasAttributeTF( isRed ? TF_NAV_BLUE_ONE_WAY_DOOR : TF_NAV_RED_ONE_WAY_DOOR ) )
		return true;
	return pArea->HasAttributes( NAV_MESH_NAV_BLOCKER ) && pArea->IsBlocked( nTeam );
}

float CTFDynameshHost::TasteOf( const DynaRider_t &rider, int iSquare, unsigned short nSerial, const Vector &vecPos )
{
	CTFBot *pBot = m_hBot;
	if ( !pBot )
		return 1.0f;

	FOR_EACH_VEC( m_Forbidden, i )
	{
		const Box_t &box = m_Forbidden[i];
		if ( vecPos.x > box.m_vecMins.x - 16.0f && vecPos.x < box.m_vecMaxs.x + 16.0f && vecPos.y > box.m_vecMins.y - 16.0f && vecPos.y < box.m_vecMaxs.y + 16.0f &&
			 vecPos.z + VEC_HULL_MAX.z > box.m_vecMins.z && vecPos.z < box.m_vecMaxs.z &&
			 ( !box.m_hRoom || box.m_hRoom->PointIsWithin( vecPos + Vector( 0, 0, 36 ) ) ) )
			return -1.0f;
	}

	float flTaste = 1.0f;
	CTFNavArea *pArea = AreaAt( iSquare, vecPos );
	if ( pArea )
	{
		if ( IsClosedTo( pArea, rider.m_nTeam ) )
			return -1.0f;

		const bool bDanger = pArea->HasAttributeTF( rider.m_nTeam == TF_TEAM_RED ? TF_NAV_BLUE_SENTRY_DANGER : TF_NAV_RED_SENTRY_DANGER );
		if ( rider.m_nTaste == SAFEST_ROUTE )
		{
			if ( pArea->IsInCombat() )
				flTaste += 3.0f * pArea->GetCombatIntensity();
			if ( bDanger )
				flTaste *= 5.0f;
		}
		else if ( rider.m_nTaste == DEFAULT_ROUTE && bDanger )
		{
			flTaste *= 2.0f;
		}

		if ( pBot->IsPlayerClass( TF_CLASS_SPY ) )
			flTaste += MIN( 2.0f * pArea->GetPlayerCount( rider.m_nTeam ), 6.0f );
		if ( pArea->HasAttributes( NAV_MESH_FUNC_COST ) )
			flTaste *= MAX( 0.05f, pArea->ComputeFuncNavCost( pBot ) );
	}

	if ( rider.m_nTaste != FASTEST_ROUTE && pBot->WasJustKilledNear( vecPos ) )
		flTaste *= 2.5f;

	if ( rider.m_nTaste == DEFAULT_ROUTE )
	{
		const unsigned int nX = (unsigned int)( (int)floorf( vecPos.x / 512.0f ) ), nY = (unsigned int)( (int)floorf( vecPos.y / 512.0f ) );
		const unsigned int nWhen = (unsigned int)( gpGlobals->curtime / 30.0f );
		unsigned int nHash = ( nX * 73856093u ) ^ ( nY * 19349663u ) ^ ( (unsigned int)rider.m_iPlayer * 83492791u ) ^ ( nWhen * 2654435761u );
		nHash = ( nHash ^ ( nHash >> 15 ) ) * 2246822519u;
		flTaste *= 1.0f + tf_bot_dynamesh_variety.GetFloat() * ( ( nHash >> 16 ) & 0xff ) / 255.0f;
	}
	return flTaste;
}


bool CTFBot::UsesDynamesh( void ) const
{
	if ( !tf_bot_use_dynamesh.GetBool() || !TFGameRules() || HasAttribute( CTFBot::IS_NPC ) )
		return false;
	if ( TFGameRules()->IsMannVsMachineMode() && GetTeamNumber() == TF_TEAM_PVE_INVADERS )
		return false;
	if ( m_Shared.InCond( TF_COND_HALLOWEEN_KART ) || m_Shared.InCond( TF_COND_HALLOWEEN_GHOST_MODE ) )
		return false;

	// the mesh is only good for normal sized players
	return GetModelScale() < 1.05f;
}

bool CTFBot::IsInClosedSpawnRoom( const CNavArea *area ) const
{
	if ( !area || ( TFGameRules()->IsMannVsMachineMode() && GetTeamNumber() == TF_TEAM_PVE_INVADERS ) )
		return false;
	return PointInClosedRespawnRoom( area->GetCenter() + Vector( 0, 0, 18 ), GetTeamNumber() );
}

bool CTFBot::WasJustKilledNear( const Vector &pos ) const
{
	return !m_deathSpotTimer.IsElapsed() && ( pos - m_deathSpot ).IsLengthLessThan( 400.0f );
}

bool CTFBot::CanPathWithoutNav( const Vector &goal )
{
	Vector vecGround;
	return UsesDynamesh() && Dynamesh_IsActive() && Dynamesh_NearestGround( GetAbsOrigin(), 96.0f, vecGround );
}

void CTFBot::OnPathComputed( const PathFollower *path )
{
	m_dynaRouteType = m_costRouteType;
}

void CTFBot::StopFollowingDynamesh( void )
{
	m_isFollowingDynamesh = false;
	m_isSwimming = false;
	ClearMoveDirection();
}

void CTFBot::KeepAfloat( void )
{
	if ( m_isSwimming || !IsAlive() || GetWaterLevel() < WL_Eyes || m_Shared.InCond( TF_COND_SWIMMING_CURSE ) || !UsesDynamesh() )
		return;

	// the navmesh goes along the bottom, only come up for air
	if ( m_didAskDynamesh && !m_isFollowingDynamesh && PlayerDrownTime() - gpGlobals->curtime > kLowOnAir )
		return;

	PressJumpButton();
}

void CTFBot::Update( void )
{
	m_didAskDynamesh = false;
	BaseClass::Update();
	if ( GoForAir() || m_didAskDynamesh )
		return;

	const bool isMidJump = !m_locomotor->IsOnGround() && !m_bIsBlastJumping && GetMoveType() == MOVETYPE_WALK && GetWaterLevel() < WL_Waist;
	if ( !isMidJump )
	{
		StopFollowingDynamesh();
	}
}

// waiting or fighting under water
bool CTFBot::GoForAir( void )
{
	if ( !IsAlive() || GetWaterLevel() < WL_Eyes || !UsesDynamesh() || !Dynamesh_IsActive() )
	{
		m_isGoingForAir = false;
		return false;
	}
	if ( m_didAskDynamesh && m_isFollowingDynamesh )
		return false;
	if ( !m_isGoingForAir && PlayerDrownTime() - gpGlobals->curtime > kLowOnAir )
		return false;

	if ( !m_isGoingForAir || m_didAskDynamesh )
	{
		m_dynaGoal = GetAbsOrigin();
	}
	m_isGoingForAir = true;
	m_dynaRoute.NeedsAir();
	const DynaRider_t rider = { entindex(), GetTeamNumber(), m_dynaRouteType, MaxSpeed() };
	m_dynaRoute.SetRider( rider );
	m_isFollowingDynamesh = SteerByDynamesh();
	return m_isFollowingDynamesh;
}

bool CTFBot::FollowDynamesh( PathFollower *path )
{
	m_didAskDynamesh = true;
	StopFollowingDynamesh();
	if ( !UsesDynamesh() || !Dynamesh_IsActive() || m_bIsBlastJumping || GetMoveType() == MOVETYPE_LADDER || m_locomotor->IsUsingLadder() )
		return false;

	const CBaseCombatCharacter *subject = path->GetSubject();
	m_dynaGoal = subject ? subject->GetAbsOrigin() : path->GetEndPosition();
	m_canNavReachGoal = ( path->GetResult() == Path::COMPLETE_PATH );

	// it can stop spinning for a jump
	const bool isSpinning = IsPlayerClass( TF_CLASS_HEAVYWEAPONS ) && m_Shared.InCond( TF_COND_AIMING );
	const DynaRider_t rider = { entindex(), GetTeamNumber(), m_dynaRouteType, isSpinning ? kSlowestClass : MaxSpeed() };
	m_dynaRoute.SetRider( rider );

	Vector look;
	bool isDeadEnd = false;
	if ( !SteerByDynamesh( &look, &isDeadEnd ) )
		return false;
	m_isFollowingDynamesh = true;

	const bool isOnGround = m_locomotor->IsOnGround() || GetWaterLevel() >= WL_Waist;
	if ( isOnGround )
	{
		m_locomotor->FaceTowards( look );
	}

	const Vector toGoal = m_dynaGoal - GetAbsOrigin();
	if ( isOnGround && fabsf( toGoal.z ) < VEC_HULL_MAX.z && toGoal.AsVector2D().IsLengthLessThan( path->GetGoalTolerance() ) )
	{
		OnMoveToSuccess( path );
		if ( path->GetAge() > 0.0f )
		{
			path->Invalidate();
		}
	}
	else if ( !isDeadEnd )
	{
		m_dynaDeadEndTimer.Start( 2.0f );
	}
	else if ( m_dynaDeadEndTimer.IsElapsed() )
	{
		m_dynaDeadEndTimer.Start( 2.0f );
		OnMoveToFailure( path, FAIL_NO_PATH_EXISTS );
		if ( path->GetAge() > 0.0f )
		{
			path->Invalidate();
		}
	}

	return true;
}

bool CTFBot::IsHeldUpOnDynamesh( const Vector &target )
{
	Vector ahead = target - GetAbsOrigin();
	ahead.z = 0.0f;
	VectorNormalize( ahead );

	const Vector start = GetAbsOrigin() + Vector( 0, 0, m_locomotor->GetStepHeight() );
	trace_t tr;
	UTIL_TraceHull( start, start + ahead * 32.0f, VEC_HULL_MIN, VEC_DUCK_HULL_MAX - Vector( 0, 0, m_locomotor->GetStepHeight() ), PhysicsSolidMaskForEntity(), this, COLLISION_GROUP_PLAYER_MOVEMENT, &tr );
	return tr.m_pEnt && ( tr.m_pEnt->IsPlayer() || s_Host.OpensFor( tr.m_pEnt ) );
}

bool CTFBot::SteerByDynamesh( Vector *look, bool *isDeadEnd )
{
	if ( MaxSpeed() < 2.0f || !CanPlayerMove() || GetMoveType() == MOVETYPE_NONE || m_Shared.IsControlStunned() || m_Shared.InCond( TF_COND_TAUNTING ) )
	{
		m_dynaRoute.HeldUp();
	}

	DynaSteer_t steer;
	if ( !m_dynaRoute.Follow( this, m_dynaGoal, steer ) )
		return false;
	if ( m_dynaRoute.IsPartial() && m_canNavReachGoal && !m_dynaRoute.IsForAir() )
		return false;
	if ( m_dynaRoute.GoalMoved( m_dynaGoal ) > MAX( 300.0f, 0.5f * m_dynaRoute.DistanceLeft( GetAbsOrigin() ) ) )
		return false;

	if ( look )
	{
		*look = steer.m_vecLook;
	}
	m_isDynameshLow = steer.m_bDuck;
	m_isNearDynameshGap = steer.m_bNearGap;
	m_isSwimming = steer.m_bSwim;

	if ( steer.m_bArrived && m_dynaRoute.IsPartial() )
	{
		if ( isDeadEnd )
		{
			*isDeadEnd = true;
		}
		return true;
	}
	if ( steer.m_bArrived && isDeadEnd && GetAbsVelocity().Length2D() < 20.0f )
	{
		// something is between us and the goal
		*isDeadEnd = true;
	}
	if ( steer.m_bWaits )
		return true;

	if ( steer.m_flStuck > 0.3f && IsHeldUpOnDynamesh( steer.m_vecTarget ) )
	{
		m_dynaRoute.HeldUp();
	}

	Vector direction = steer.m_vecTarget - GetAbsOrigin();
	direction.z = 0.0f;
	const float range = VectorNormalize( direction );
	const float runSpeed = MAX( 1.0f, m_locomotor->GetRunSpeed() );
	const float speed = steer.m_bExact ? MIN( 1.0f, steer.m_flSpeed * kSlowestClass / runSpeed ) : steer.m_flSpeed;
	direction *= ( range > 1.0f ) ? speed : 0.0f;

	if ( steer.m_bSwim )
	{
		const float up = steer.m_flSwimZ - GetAbsOrigin().z;
		const bool isUnder = GetWaterLevel() >= WL_Eyes;
		if ( steer.m_bJump || up > ( isUnder ? 24.0f : 3.0f ) )
		{
			PressJumpButton();
		}
		else if ( isUnder || up < -3.0f )
		{
			direction.z = clamp( up / 16.0f, -1.0f, 1.0f );
		}
	}
	else if ( steer.m_bFallsShort && IsPlayerClass( TF_CLASS_SCOUT ) && !m_locomotor->IsOnGround() && CanAirDash() )
	{
		PressJumpButton();
	}
	else if ( m_locomotor->IsOnGround() && !m_locomotor->IsClimbingOrJumping() && ( steer.m_bJump || ( !steer.m_bNearGap && ( steer.m_flStuck > 1.0f || ( steer.m_flStuck > 0.4f && GetAbsVelocity().Length2D() < 20.0f ) ) ) ) )
	{
		if ( IsPlayerClass( TF_CLASS_HEAVYWEAPONS ) && m_Shared.InCond( TF_COND_AIMING ) )
		{
			m_lowerMinigunTimer.Start( 1.0f );
			ReleaseFireButton();
			ReleaseSpecialFireButton();
		}
		else
		{
			m_locomotor->Jump();
		}
	}

	if ( steer.m_bTooSlow && m_Shared.InCond( TF_COND_AIMING ) )
	{
		m_lowerMinigunTimer.Start( 1.0f );
		ReleaseFireButton();
		ReleaseSpecialFireButton();
	}

	if ( steer.m_bDuck )
	{
		PressCrouchButton( 0.1f );
	}

	SetMoveDirection( direction, steer.m_bExact || !m_locomotor->IsOnGround() );
	if ( range > 1.0f && speed > 0.0f )
	{
		m_locomotor->SetDesiredSpeed( runSpeed );
		m_locomotor->ILocomotion::Approach( steer.m_vecTarget );
	}
	return true;
}
