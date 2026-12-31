// Navigation mesh for bots that builds itself while the map runs. No .nav file or nodes needed.
// To use it in another Source 2013 mod:
// 1. add game/shared/dynamesh, game/server/dynamesh and game/client/dynamesh to the projects
// 2. give every bot a CDynameshRoute, call Follow() and press the buttons it asks for
// 3. if your bots aren't fake clients or you have your own doors, pass an IDynameshHost to Dynamesh_SetHost()

#ifndef DYNAMESH_H
#define DYNAMESH_H
#ifdef _WIN32
#pragma once
#endif

#include "dynamesh/dynamesh_shared.h"
#include "utlvector.h"

class CBaseEntity;
class CBasePlayer;
class CDynamesh;
struct DynaOpen_t;

// what the bot can do, read from its hull and cvars
struct DynaMover_t
{
	float	m_flHalfWidth;
	float	m_flHeight;
	float	m_flDuckHeight;
	float	m_flStep;
	float	m_flJump;			// feet height at the top of a jump
	float	m_flDuckLift;		// extra from crouch jumping
	float	m_flSpeed;
	float	m_flFastest;		// gaps that only faster bots can jump count up to this
	float	m_flGravity;
	float	m_flSafeDrop;		// no damage
	float	m_flMostDrop;		// hurts, but still an option
};

// who a route is for
struct DynaRider_t
{
	int		m_iPlayer;
	int		m_nTeam;
	int		m_nTaste;			// up to the host
	float	m_flSpeed;			// how fast it runs, for gaps. 0 = like DynaMover_t
};

// Something only one player bumps into and can stand on. The mesh fills in the last three.
struct DynaPerch_t
{
	EHANDLE			m_hEntity;
	int				m_iPlayer;
	Vector			m_vecMins, m_vecMaxs;
	int				m_iSquare;
	unsigned short	m_nSerial;
	float			m_flLinked;
};

// Override what your mod does differently.
class IDynameshHost
{
public:
	virtual ~IDynameshHost() {}

	// How much worse than usual a place is for this rider: 1 = not at all, < 0 = not allowed there.
	virtual float	TasteOf( const DynaRider_t &rider, int iSquare, unsigned short nSerial, const Vector &vecPos )	{ return 1.0f; }

	// a search for this rider is about to start
	virtual void	StartTasting( const DynaRider_t &rider )	{}

	// default: fake clients
	virtual bool	IsBot( CBasePlayer *pPlayer );

	// Solid, but can the bot open it? Default: unlocked doors that open on use or touch.
	virtual bool	CanOpen( CBaseEntity *pEntity );

	// Can the bot push it away? Default: light physics props, and props that come loose on pickup.
	virtual bool	CanShove( CBaseEntity *pEntity );

	// Can you jump on top? Default: anything that isn't a moving or wobbly physics prop.
	virtual bool	HoldsUp( CBaseEntity *pEntity );

	// Breaks when touched, so it's neither a wall nor a floor. Default: breakables with that flag.
	virtual bool	GivesWay( CBaseEntity *pEntity );

	// Extra places to start scanning from. It already starts at the bots and at every entity.
	virtual void	AddStartingPoints( CUtlVector< Vector > &points ) {}

	// what it bumps into
	virtual unsigned int	SolidMask( CBasePlayer *pBot )	{ return MASK_PLAYERSOLID; }

	// everything else that's solid is for everyone
	virtual void	ListPerches( CUtlVector< DynaPerch_t > &perches ) {}

	virtual void	GetMover( CBasePlayer *pBot, DynaMover_t &mover );

	// nobody can move yet, so scanning goes first and takes longer
	virtual bool	IsBeforeStart( void )	{ return false; }

	// CDynameshAreas keeps different kinds apart
	virtual int		KindOf( const Vector &vecPos )	{ return 0; }

	// Seconds until the map fires this input at the entity, < 0 if it won't. Used to know how long a wind stays off.
	virtual float	TimeOfInput( CBaseEntity *pEntity, const char *pszInput )	{ return -1.0f; }
};

// NULL = defaults. Must stay valid as long as the mesh exists.
void Dynamesh_SetHost( IDynameshHost *pHost );

bool Dynamesh_IsActive( void );

void Dynamesh_Rebuild( void );

// usable before that too
bool Dynamesh_IsComplete( void );
unsigned int Dynamesh_ShapeStamp( void );	// goes up when the mesh changes, starts at 0 again for a new one
bool Dynamesh_IsUpToDate( void );		// no changes left to process

// For changes it can't notice itself. Moved, removed or non-solid entities are picked up automatically.
void Dynamesh_MarkChanged( const Vector &vecMins, const Vector &vecMaxs );

bool Dynamesh_NearestGround( const Vector &vecPoint, float flMaxDistance, Vector &vecGround );

// no traces, so it's cheap
bool Dynamesh_CanWalkStraight( const Vector &vecFrom, const Vector &vecTo );

// stronger than walking speed, on or off
bool Dynamesh_IsWindy( const Vector &vecPos );
bool Dynamesh_IsWindSoon( const Vector &vecPos );	// on, or coming back soon
bool Dynamesh_IsWindOn( const Vector &vecPos );

// trigger_push that lifts you
bool Dynamesh_IsUpdraft( CBaseEntity *pTrigger );

bool Dynamesh_IsBesideUpdraft( const Vector &vecMins, const Vector &vecMaxs );

// closest exit for someone in an updraft
bool Dynamesh_FindOpening( const Vector &vecFeet, Vector &vecOut );

// near one of the ends of a ladder
bool Dynamesh_LeavesLadder( CBasePlayer *pPlayer, Vector &vecEnd );

bool Dynamesh_FindDismount( CBasePlayer *pPlayer, Vector &vecOff, bool &bTop );

// Last resort if there's no way: the edge with the least fall damage that leads to the goal.
// Takes a few ms, don't call it every tick.
struct DynaFall_t
{
	Vector	m_vecEdge;
	Vector	m_vecOut;			// walk off this way
	Vector	m_vecLand;
	float	m_flHurts;
	bool	m_bJump;			// over a railing
};
bool Dynamesh_FindFall( CBasePlayer *pBot, const Vector &vecGoal, float flMostHurt, DynaFall_t &fall );

// drops you can't jump back up, for tests
struct DynaDrop_t
{
	Vector	m_vecEdge;
	Vector	m_vecLand;
};
void Dynamesh_ListDrops( CUtlVector< DynaDrop_t > &drops );

// same for getting out of the water and swimming under things
void Dynamesh_ListSwims( CUtlVector< DynaDrop_t > &swims );

struct DynaArea_t
{
	Vector	m_vecCorner[4];		// low x low y, high x low y, low x high y, high x high y
	int		m_nKind;			// IDynameshHost::KindOf
	int		m_iFirstLink;
	bool	m_bCrouch;
	bool	m_bHurt;
	bool	m_bSwims;
};
struct DynaAreaLink_t
{
	int		m_iTo;
	int		m_iNext;
	float	m_flUp;				// how high it jumps or drops, 0 = walks
};

// Everything that can be reached from some points, as rectangles. For picking places to go.
class CDynameshAreas
{
public:
	CDynameshAreas() : m_nPhase( DONE ), m_iNext( 0 ) {}

	void			Clear( void );
	void			Start( const CUtlVector< Vector > &starts );
	bool			Work( double flUntil );			// true when it's done
	bool			IsWorking( void ) const			{ return m_nPhase != DONE; }

	// -1 = none
	int				AreaOf( int iSquare, unsigned short nSerial ) const;
	int				AreaAt( const Vector &vecPos, float flMaxDistance ) const;

	CUtlVector< DynaArea_t >		m_Areas;
	CUtlVector< DynaAreaLink_t >	m_Links;

private:
	enum { FLOOD, GROUP, LINK, DONE };
	enum { UNREACHED = -2, NO_AREA = -1 };
	struct Mark_t
	{
		int				m_iArea;
		int				m_nKind;
		unsigned short	m_nSerial;
	};

	void			Reach( int iSquare );
	bool			IsMarked( int iSquare ) const;	// and it's still the same square
	void			Group( int iSeed );
	void			AddLinks( int iSquare );
	void			AddLink( int iFrom, int iTo, float flUp );

	int							m_nPhase;
	int							m_iNext;
	CUtlVector< Mark_t >		m_Marks;	// by square index
	CUtlVector< int >			m_Todo;
};

struct DynaStop_t
{
	Vector			m_vecPos;
	Vector			m_vecTakeOff;	// where to leave the ground
									// for doors: line up here
	Vector			m_vecLand;		// ladders: the other end
	float			m_flOverZ;		// feet have to clear this
	int				m_iSquare;
	int				m_iHop;			// -1 = walking
	unsigned short	m_nSerial;
	unsigned char	m_nWay;			// DynaWay_t
	bool			m_bHole;		// narrow hole
	bool			m_bBrink;		// deadly edge
	bool			m_bCrouch;
	bool			m_bSwims;		// feet height when floating
};

// what to do this tick
struct DynaSteer_t
{
	Vector	m_vecTarget;
	Vector	m_vecLook;			// look here
	Vector	m_vecLadderEnd;
	Vector	m_vecLadderOff;
	CBaseEntity *m_pDoor;		// open it, or wait for it
	float	m_flSpeed;			// 0-1, more for gaps that need it
	float	m_flStuck;
	bool	m_bJump;			// this tick
	bool	m_bDuck;
	bool	m_bFallsShort;		// in the air, double jump if it can
	bool	m_bTooSlow;			// for the gap ahead
	bool	m_bNearGap;			// don't hop to get unstuck
	bool	m_bLadder;
	bool	m_bWaits;			// ladder's taken, stay clear
	bool	m_bLadderJump;		// no dismount, look at m_vecLadderOff and jump
	bool	m_bExact;			// stay exactly on the line
	bool	m_bFloating;		// in an updraft, don't jump or duck
	bool	m_bSwim;			// Get the feet to m_flSwimZ: hold jump to go up. With m_bJump keep holding it, that's how to get out.
	float	m_flSwimZ;
	bool	m_bArrived;
};

// One per bot.
class CDynameshRoute
{
public:
	CDynameshRoute();
	~CDynameshRoute();

	void			Clear( void );

	// Call every time the bot moves. Asks for routes, follows them, asks again when something changed. False = no route (yet).
	bool			Follow( CBasePlayer *pBot, const Vector &vecGoal, DynaSteer_t &steer );

	// only checks if there's a way. True when there's an answer, see IsPartial and IsHopeless
	bool			Look( const Vector &vecFrom, const Vector &vecGoal );

	// no drops it can't get back up from
	void			ComeBack( bool bComeBack, bool bNoLeaps = false );

	void			SetRider( const DynaRider_t &rider );
	const DynaRider_t &Rider( void ) const { return m_Rider; }

	// how far the goal is from the one this route was made for
	float			GoalMoved( const Vector &vecGoal ) const { return m_flPlanned > 0.0f ? m_vecPlannedGoal.DistTo( vecGoal ) : 0.0f; }

	// only gets close to the goal
	bool			IsPartial( void ) const { return m_bPartial; }
	// made before the mesh was done
	bool			IsEarly( void ) const { return m_bPlannedEarly; }
	bool			FindEnd( Vector &vecEnd ) const;
	void			NeedsAir( void )		{ m_bGasps = true; }
	bool			IsForAir( void ) const	{ return m_bGasps || m_bForAir; }
	bool			HasRoute( void ) const { return m_iStop < m_Stops.Count(); }
	bool			IsWaiting( void ) const { return m_bWaiting; }

	// found nothing
	bool			IsHopeless( void ) const { return m_bFailed && !HasRoute(); }

	bool			IsAnswered( const Vector &vecGoal ) const;

	float			DistanceLeft( const Vector &vecFrom ) const;

	// call it when the bot stands still on purpose, or it counts as stuck
	void			HeldUp( void );

	// fell to its death, the next one avoids that spot
	void			Died( void );

	const Vector	&Goal( void ) const { return m_vecGoal; }

	int				StopsLeft( void ) const { return m_Stops.Count() - m_iStop; }
	const Vector	&StopAt( int i ) const { return m_Stops[m_iStop + i].m_vecPos; }
	int				WayTo( int i ) const { return m_Stops[m_iStop + i].m_nWay; }		// DynaWay_t
	bool			IsLastBit( void ) const;		// just a few steps left
	bool			IsHopping( void ) const;		// next up or in progress: jump, drop or ladder
	bool			PastWind( Vector &vecOut ) const;
	bool			LastDrop( Vector &vecLand ) const;
	// Drops, gaps and updrafts it may not get back from. flAhead: way to the first one, vecLand: past the last one within flWithin.
	bool			NextDrop( const Vector &vecFrom, float flWithin, float &flAhead, Vector &vecLand ) const;

private:
	friend class CDynamesh;

	CDynameshRoute( const CDynameshRoute & );
	CDynameshRoute &operator=( const CDynameshRoute & );

	void			Ask( const Vector &vecFrom, const Vector &vecGoal );
	void			SetStop( int iStop );
	void			Answer( bool bFound, bool bPartial );
	void			Advance( const Vector &vecFeet, bool bOnGround, bool bSwims );
	void			PickAim( const Vector &vecFeet, bool bSwims );
	bool			StillGood( const Vector &vecFeet ) const;
	void			LookOverhead( void );
	bool			IsLowAhead( const Vector &vecFeet ) const;
	void			GiveUpOnStop( void );
	void			SteerHop( CBasePlayer *pBot, const DynaStop_t &stop, DynaSteer_t &steer );
	void			SteerLeap( CBasePlayer *pBot, const DynaStop_t &stop, DynaSteer_t &steer );
	void			HoldSpeed( CBasePlayer *pBot, DynaSteer_t &steer ) const;
	void			SteerLanding( CBasePlayer *pBot, const DynaStop_t &stop, DynaSteer_t &steer );
	void			SteerWind( CBasePlayer *pBot, const DynaStop_t &stop, DynaSteer_t &steer, bool bWait = false );
	void			SteerSwim( CBasePlayer *pBot, const DynaStop_t &stop, DynaSteer_t &steer );
	float			SwimHeight( const Vector &vecFeet ) const;
	bool			SwimAround( CBasePlayer *pBot, DynaSteer_t &steer );
	void			FindDetour( CBasePlayer *pBot, const DynaSteer_t &steer );
	void			KeepOutOfRock( CBasePlayer *pBot );
	bool			IsGoalBelow( void );
	bool			IsSameWater( const DynaStop_t &stop, const Vector &vecFeet, float &flTop ) const;
	bool			IsNotMyTurn( bool bTaken, float flMost );
	bool			RideWind( const Vector &vecFeet );
	bool			IntoWind( const Vector &vecFeet ) const;
	bool			CanLand( const DynaStop_t &stop );
	Vector			LandingPlace( const DynaStop_t &stop, float flLater ) const;
	bool			IsLeap( const DynaStop_t &stop ) const;
	float			FindLeapLine( CBasePlayer *pBot, const DynaStop_t &stop, const Vector &vecAlong ) const;
	void			LookForDoor( const Vector &vecFrom, const Vector &vecTo );
	Vector			SlipPast( CBasePlayer *pBot, const Vector &vecFeet, const Vector &vecTo );

	CUtlVector< DynaStop_t >	m_Stops;
	int				m_iStop;			// next
	int				m_iAim;				// walks straight at this one

	Vector			m_vecGoal;
	Vector			m_vecAskedFrom;
	Vector			m_vecAskedGoal;
	Vector			m_vecPlannedGoal;

	float			m_flNextAsk;
	float			m_flPlanned;
	float			m_flNextCheck;
	float			m_flNextAim;
	float			m_flLastFollow;
	EHANDLE			m_hDoor;
	float			m_flNextDoorLook;
	float			m_flOnStop;
	float			m_flNearest;
	Vector			m_vecAfloat;		// where it's been since m_flAfloat, on something loose
	float			m_flAfloat;
	Vector			m_vecSeeded;		// asked for a square of its own here
	float			m_flOnGround;
	float			m_flTurn;			// turn in the wind
	float			m_flTurnAsked;
	int				m_iLooked;			// checked for deadly edges up to here
	float			m_flRunUp;			// 0 = no run-up
	int				m_nRunUps;

	// what it was trying to reach, a new route may start with the same thing
	Vector		m_vecTried;
	Vector		m_vecTriedFrom;
	float		m_flTried;
	float		m_flTriedFor;
	float		m_flTriedNearest;
	int			m_nTriedRunUps;
	float			m_flLeapLine;		// sideways offset, FLT_MAX = not checked
	bool			m_bLegsUp;
	float			m_flFurther;		// lands a bit further to be safe
	Vector			m_vecDetour[2];		// around something under water, last one first
	int				m_nDetour;
	bool			m_bGasps;			// almost out of air
	bool			m_bForAir;			// route goes to the closest air
	float			m_flDetour;
	float			m_flNextFeel;
	Vector			m_vecFree;			// last spot in the water that wasn't inside of terrain
	float			m_flOnRock;
	float			m_flNextGoalLook;
	bool			m_bGoalBelow;		// at the bottom of the water the route ends in
	EHANDLE			m_hOnto;			// in case it moves away
	Vector			m_vecOnto;

	DynaStop_t		m_LastFrom;			// last good ground
	DynaStop_t		m_LastTo;
	float			m_flLastGood;

	DynaRider_t		m_Rider;
	int				m_nPartials;		// in a row, for the same goal
	int				m_nWindSeen;
	bool			m_bWaiting;			// waiting for an answer
	bool			m_bPartial;
	bool			m_bPlannedEarly;		// the mesh wasn't finished
	bool			m_bRuns;			// can't stop inside the wind
	bool			m_bFailed;
	bool			m_bReplan;
	bool			m_bListed;
	bool			m_bComeBack;
	bool			m_bNoLeaps;
};

// Everything a bot can reach from a point. For finding out where the map continues and what blocks it.
struct DynaPlace_t
{
	Vector			m_vecPos;
	float			m_flFar;			// walking distance
	bool			m_bNoWayBack;
	bool			m_bHurts;
};

enum
{
	DYNA_BESIDE_REACHED	= 1,
	DYNA_BESIDE_OTHERS	= 2,
};

class CDynameshReach
{
public:
	CDynameshReach();
	~CDynameshReach();

	void			Clear( void );

	// takes a while, the old answer stays until it's done
	void			Look( const Vector &vecFrom );

	// Backwards: everywhere from where a bot could get to this box.
	void			LookBack( const Vector &vecMins, const Vector &vecMaxs );
	bool			IsLooking( void ) const	{ return m_bLooking; }
	bool			IsKnown( void ) const	{ return m_flKnown > 0.0f; }
	float			KnownSince( void ) const { return m_flKnown; }

	bool			FindPlace( const Vector &vecMins, const Vector &vecMaxs, const Vector &vecNear, DynaPlace_t &place ) const;
	void			CollectPlaces( const Vector &vecMins, const Vector &vecMaxs, CUtlVector< DynaPlace_t > &places, int nMost ) const;

	// reachable or not
	bool			NearestPlace( const Vector &vecGoal, DynaPlace_t &place ) const;

	// reachable places next to a box, unreachable ones, or both (then the box is probably what's blocking)
	int				WhatIsBeside( const Vector &vecMins, const Vector &vecMaxs ) const;

private:
	friend class CDynamesh;

	CDynameshReach( const CDynameshReach & );
	CDynameshReach &operator=( const CDynameshReach & );

	struct Square_t
	{
		float			m_flCost;		// < 0: not reached
		unsigned short	m_nSerial;
		bool			m_bDone;
		bool			m_bFell;
		bool			m_bHurt;
	};

	bool			Work( double flUntil );
	bool			ListSteps( double flUntil );
	void			Reach( int iSquare, float flCost, bool bFell, bool bHurt );
	bool			IsReached( int iSquare ) const;

	CUtlVector< Square_t >	m_Squares;	// by square index
	CUtlVector< Square_t >	m_Next;		// work in progress
	CUtlVector< DynaOpen_t >	m_Open;
	float			m_flKnown;
	bool			m_bLooking;

	struct Step_t
	{
		int				m_iFrom;
		int				m_iNext;
	};
	bool			m_bBack;
	int				m_iListed;
	CUtlVector< int >		m_FirstStep;
	CUtlVector< Step_t >	m_Steps;
};

#endif // DYNAMESH_H
