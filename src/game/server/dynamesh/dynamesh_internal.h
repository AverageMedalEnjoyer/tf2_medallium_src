// Internals, only the dynamesh files include this.
// dynamesh.cpp: lifetime, budget per tick
// _grid: squares and links
// _probe: movement checks
// _scan: exploring the map
// _update: noticing changes
// _search: pathfinding
// _reach: what can be reached
// _route: following a route
// _shape: how squares are drawn
// _areas: rectangles for code that needs nav areas
// _debug: view and console commands

#ifndef DYNAMESH_INTERNAL_H
#define DYNAMESH_INTERNAL_H
#ifdef _WIN32
#pragma once
#endif

#include "dynamesh/dynamesh.h"
#include "igamesystem.h"
#include "entitylist.h"
#include "engine/IEngineTrace.h"
#include "tier0/platform.h"

// columns of one square, blocks of 16x16 columns, only made when needed
const int DYNA_BLOCK_SIDE		= 16;
const int DYNA_BLOCK_COLUMNS	= DYNA_BLOCK_SIDE * DYNA_BLOCK_SIDE;
const int DYNA_GRID_SIDE		= (int)( ( 2 * MAX_COORD_INTEGER ) / DYNAMESH_SQUARE_SIZE );
const int DYNA_BLOCKS_SIDE		= DYNA_GRID_SIDE / DYNA_BLOCK_SIDE;

// opposite side = +2
const int DYNA_SIDES = 4;
extern const int g_DynaSideX[DYNA_SIDES];
extern const int g_DynaSideY[DYNA_SIDES];

inline int Dyna_Opposite( int iSide )	{ return ( iSide + 2 ) & 3; }

enum
{
	DYNA_SF_CROUCH		= ( 1 << 0 ),
	DYNA_SF_HURT		= ( 1 << 1 ),
	DYNA_SF_WATER		= ( 1 << 2 ),		// can drown
	DYNA_SF_QUEUED		= ( 1 << 3 ),		// not explored yet
	DYNA_SF_EXPLORED	= ( 1 << 4 ),
	DYNA_SF_ALIVE		= ( 1 << 5 ),
	DYNA_SF_DEADLY		= ( 1 << 6 ),		// nobody goes here
	DYNA_SF_BLOWN		= ( 1 << 7 ),		// strong wind when it's on
};

// also in m_nLow
enum
{
	DYNA_LOW_SWIMS		= ( 1 << 4 ),		// at least waist deep
	DYNA_LOW_WET		= ( 1 << 5 ),
	DYNA_LOW_MOVED		= ( 1 << 6 ),		// off an edge, once is enough
	DYNA_LOW_PERCH		= ( 1 << 7 ),		// on top of a DynaPerch_t
};

// how much of a body is under water when it floats, and where its eyes are
const float DYNA_FLOAT = 0.66f;
const float DYNA_EYES = 0.79f;
const float DYNA_WAIST = 0.647f;

// 44 bytes, keep it small
struct DynaSquare_t
{
	float			m_flZ;
	short			m_nX, m_nY;				// column
	int				m_iNext;				// next in the column, or in the free list
	int				m_iSide[DYNA_SIDES];	// E N W S
	int				m_iHopsOut;
	int				m_iHopsIn;
	unsigned short	m_nSerial;				// to spot reused ones
	signed char		m_nOffX, m_nOffY;		// offset to where there's room, in 1/4 units
	signed char		m_nNormalX, m_nNormalY;	// * 100
	unsigned char	m_nGround;				// DynaGround_t
	unsigned char	m_nFlags;
	unsigned char	m_nTrouble;				// times a bot failed to get here
	unsigned char	m_nLow;					// bit per side

	inline bool		IsAlive( void ) const	{ return ( m_nFlags & DYNA_SF_ALIVE ) != 0; }
	inline bool		Swims( void ) const		{ return ( m_nLow & DYNA_LOW_SWIMS ) != 0; }
	inline float	X( void ) const	{ return ( m_nX + 0.5f ) * DYNAMESH_SQUARE_SIZE - MAX_COORD_INTEGER + m_nOffX * 0.25f; }
	inline float	Y( void ) const	{ return ( m_nY + 0.5f ) * DYNAMESH_SQUARE_SIZE - MAX_COORD_INTEGER + m_nOffY * 0.25f; }
	inline Vector	Pos( void ) const { return Vector( X(), Y(), m_flZ ); }
};

// jumps, drops, ladders, doors
struct DynaHop_t
{
	int				m_iNext;
	int				m_iNextIn;
	int				m_iFrom;
	int				m_iTo;
	Vector			m_vecTakeOff;
	Vector			m_vecLand;
	float			m_flOverZ;
	float			m_flNeeds;				// speed to jump the gap
	short			m_nOwner;				// player this is for, 0 = everyone
	unsigned short	m_nSerial;
	unsigned char	m_nWay;					// DynaWay_t
	unsigned char	m_nFailed;
	bool			m_bAlive;
	bool			m_bHurt;
	bool			m_bLoose;
	bool			m_bHole;
	bool			m_bGap;					// jump over a deep hole
};

// search data per square
struct DynaNode_t
{
	float			m_flCost;
	float			m_flLong;				// plain distance, without the penalties
	float			m_flNoAir;				// how much of it since the last breath
	int				m_iFrom;
	int				m_iHop;					// -1 = walked
	unsigned int	m_nStamp;				// search number << DYNA_NODE_BITS, plus flags
	unsigned int	m_nTasted;				// search number
	float			m_flTaste;
};

enum
{
	DYNA_NODE_DONE		= 1,				// closed
	DYNA_NODE_CLIMBED	= 2,				// had to climb onto something
	DYNA_NODE_FELL		= 4,				// dropped somewhere it can't get back from
	DYNA_NODE_BITS		= 3
};

// Pool that never moves its items and reuses freed ones.
template < class T, int BITS >
class CDynaPool
{
public:
	enum { PER_PAGE = 1 << BITS, MAX_PAGES = 256 };

	CDynaPool() : m_nPages( 0 ), m_iFree( -1 ), m_nTop( 0 ), m_nUsed( 0 ) {}
	~CDynaPool() { Purge(); }

	inline T		&operator[]( int i )		{ return m_pPages[ i >> BITS ][ i & ( PER_PAGE - 1 ) ]; }
	inline const T	&operator[]( int i ) const	{ return m_pPages[ i >> BITS ][ i & ( PER_PAGE - 1 ) ]; }

	// zeroed, serial + 1
	int Take( void )
	{
		int i = m_iFree;
		if ( i >= 0 )
		{
			m_iFree = (*this)[i].m_iNext;
		}
		else
		{
			i = m_nTop;
			if ( ( i >> BITS ) >= m_nPages )
			{
				if ( m_nPages == MAX_PAGES )
					return -1;

				T *pPage = (T *)malloc( sizeof( T ) * PER_PAGE );
				if ( !pPage )
					return -1;
				memset( (void *)pPage, 0, sizeof( T ) * PER_PAGE );
				m_pPages[m_nPages++] = pPage;
			}
			m_nTop++;
		}

		T &item = (*this)[i];
		const unsigned short nSerial = item.m_nSerial + 1;
		memset( (void *)&item, 0, sizeof( T ) );
		item.m_nSerial = nSerial;
		m_nUsed++;
		return i;
	}

	void GiveBack( int i )
	{
		(*this)[i].m_nSerial++;
		(*this)[i].m_iNext = m_iFree;
		m_iFree = i;
		m_nUsed--;
	}

	void Purge( void )
	{
		for ( int i = 0; i < m_nPages; i++ )
			free( m_pPages[i] );
		m_nPages = m_nTop = m_nUsed = 0;
		m_iFree = -1;
	}

	int Count( void ) const	{ return m_nUsed; }
	int Top( void ) const	{ return m_nTop; }		// all indices are below this
	int Bytes( void ) const	{ return m_nPages * PER_PAGE * sizeof( T ); }

private:
	T	*m_pPages[MAX_PAGES];
	int	m_nPages;
	int	m_iFree;
	int	m_nTop;
	int	m_nUsed;
};

struct DynaBlock_t
{
	int				m_iFirst[DYNA_BLOCK_COLUMNS];
	unsigned short	m_nChanged[DYNA_BLOCK_SIDE];	// dirty columns, one bit each
	float			m_flChangedLow, m_flChangedHigh;
	bool			m_bChanged;
	int				m_nX, m_nY;
	int				m_nSquares;
	unsigned int	m_nStamp;
};

// anything solid that might move or go away
struct DynaTracked_t
{
	EHANDLE			m_hEntity;
	Vector			m_vecOrigin;		// last known
	QAngle			m_vecAngles;
	Vector			m_vecMins, m_vecMaxs;
	float			m_flNextLook;		// moving things aren't checked every time
	unsigned char	m_nKind;
	bool			m_bMoved;
};

struct DynaHurt_t
{
	EHANDLE			m_hTrigger;
	Vector			m_vecMins, m_vecMaxs;
	bool			m_bDeadly;
};

// queue for ladders
struct DynaTurn_t
{
	Vector			m_vecTop;
	EHANDLE			m_hTurn;
	float			m_flTurn;
};

enum { DYNA_WIND_CELLS = 32 };

// trigger_push stronger than walking or gravity
struct DynaWind_t
{
	EHANDLE			m_hTrigger;
	Vector			m_vecMins, m_vecMaxs;
	Vector			m_vecPush;			// units/s
	float			m_flLong;
	float			m_flBackAt;			// off until then, 0 = no idea
	bool			m_bLifts;
	bool			m_bOnLadders;
	bool			m_bOn;
	EHANDLE			m_hTurn;
	float			m_flTurn;
	float			m_flAsked[MAX_PLAYERS + 1];

	// cells with a roof, where hovering is safe
	float			m_flCell;
	int				m_nCellsX, m_nCellsY;
	bool			m_bRoof[DYNA_WIND_CELLS][DYNA_WIND_CELLS];
};

struct DynaFloor_t
{
	Vector			m_vecNormal;
	bool			m_bGood;
};

enum DynaWalk_t
{
	DYNA_WALK_THERE = 0,
	DYNA_WALK_WALL,
	DYNA_WALK_EDGE,
	DYNA_WALK_HOLE,
	DYNA_WALK_UP,				// swims, and floats up from there
};

// binary heap, cheapest first
struct DynaOpen_t
{
	float	m_flTotal;
	int		m_iSquare;
};

void Dyna_HeapPush( CUtlVector< DynaOpen_t > &heap, int iSquare, float flTotal );
int Dyna_HeapPop( CUtlVector< DynaOpen_t > &heap );

struct DynaStep_t
{
	int		m_iTo;
	int		m_iHop;			// -1 = walking
	float	m_flCost;
	float	m_flLong;
};

const int DYNA_MOST_STEPS = 64;

class CDynaFilter : public CTraceFilter
{
public:
	CDynaFilter() : m_bDoorsOpen( false ) {}
	virtual bool ShouldHitEntity( IHandleEntity *pHandleEntity, int contentsMask );

	bool	m_bDoorsOpen;				// pretend all doors are open
};

struct DynaCorner_t;

class CDynamesh : public CAutoGameSystemPerFrame, public IEntityListener, public IDynameshView
{
public:
	CDynamesh();
	~CDynamesh();

	virtual void	LevelShutdownPreEntity( void );
	virtual void	Shutdown( void );
	virtual void	FrameUpdatePreEntityThink( void );
	virtual void	FrameUpdatePostEntityThink( void );

	void			SetHost( IDynameshHost *pHost );
	IDynameshHost	*Host( void )				{ return m_pHost; }
	bool			IsActive( void ) const		{ return m_bActive; }
	bool			IsComplete( void ) const	{ return m_bActive && !m_bScanning; }
	bool			IsUpToDate( void ) const	{ return IsComplete() && m_iAgain >= m_Again.Count(); }
	CBaseEntity		*DoorBetween( const Vector &vecFrom, const Vector &vecTo );
	bool			LadderDismount( const Vector &vecEnd, const Vector &vecTowards, Vector &vecDismount );
	void			Rebuild( void );
	const DynaMover_t &Mover( void ) const		{ return m_Mover; }

	// take-off speed for a jump
	float			SpeedToLeap( float flFar, float flDown, bool bLegsUp = false ) const;
	bool			CanTake( const DynaHop_t &hop, const DynaRider_t *pRider ) const;
	bool			IsLowTowards( const Vector &vecFrom, const Vector &vecTo );

	inline DynaSquare_t &GetSquare( int i )	{ return m_Squares[i]; }
	inline DynaHop_t &GetHop( int i )			{ return m_Hops[i]; }
	bool			IsSquare( int i, unsigned short nSerial ) const;
	int				NearestSquare( const Vector &vecPoint, float flMaxDistance, float flUp = 24.0f, float flDown = 96.0f );
	float			GroundUnder( const Vector &vecPoint );
	int				StepOver( int iSquare, int nX, int nY, bool *pLow = NULL );
	bool			NeedsCrouch( int iFrom, int iTo );
	bool			CanWalkStraight( int iSquare, const Vector &vecFrom, const Vector &vecTo );

	bool			IsInTheWay( CBaseEntity *pEntity, bool bDoorsOpen );
	bool			CrossesPerch( int iPlayer, const Vector &vecFrom, const Vector &vecTo ) const;
	void			MarkChanged( const Vector &vecMins, const Vector &vecMaxs );
	virtual void	OnEntitySpawned( CBaseEntity *pEntity );
	virtual void	OnEntityDeleted( CBaseEntity *pEntity );
	const DynaWind_t *WindAt( const Vector &vecPos ) const;
	bool			IsUpdraft( CBaseEntity *pTrigger ) const;
	bool			IsBesideUpdraft( const Vector &vecMins, const Vector &vecMaxs ) const;
	bool			IsBlownAway( int iFrom, int iTo, float flFar, bool bLadder = false, bool bCalm = false ) const;
	bool			IsShelter( const DynaStop_t &stop ) const;
	bool			FloatTo( const Vector &vecFeet, const Vector &vecUnder, Vector &vecNext ) const;
	bool			IsAloft( const Vector &vecFeet ) const;
	bool			IsWindTaken( CBasePlayer *pBot, const Vector &vecTakeOff );
	bool			IsLadderTaken( CBasePlayer *pBot, const Vector &vecOn, const Vector &vecOff );
	bool			LeavesLadder( CBasePlayer *pPlayer, Vector &vecEnd ) const;
	bool			FindDismount( CBasePlayer *pPlayer, Vector &vecOff, bool &bTop );
	bool			FindOpening( const Vector &vecFeet, int iSquare, DynaStop_t &stop );
	bool			IsLifted( int iSquare ) const;
	int				WindStamp( void ) const		{ return m_nWindStamp; }
	unsigned int	ShapeStamp( void ) const	{ return m_nShapeStamp; }

	bool			Seed( const Vector &vecPoint );

	void			Ask( CDynameshRoute *pRoute );
	void			Forget( CDynameshRoute *pRoute );
	void			AddRoute( CDynameshRoute *pRoute )		{ m_Routes.AddToTail( pRoute ); }
	void			RemoveRoute( CDynameshRoute *pRoute )	{ Forget( pRoute ); m_Routes.FindAndFastRemove( pRoute ); }
	int				CollectSteps( int iSquare, DynaStep_t *pSteps, const DynaRider_t *pRider = NULL );
	bool			IsOneWay( const DynaHop_t &hop );
	bool			MayBeOneWay( const DynaHop_t &hop );
	bool			IsOverGap( const Vector &vecFrom, const Vector &vecTo, float flOverZ );
	void			ListDrops( CUtlVector< DynaDrop_t > &drops );
	void			ListSwims( CUtlVector< DynaDrop_t > &swims );
	void			AddReach( CDynameshReach *pReach );
	void			RemoveReach( CDynameshReach *pReach )	{ m_Reaching.FindAndRemove( pReach ); }
	bool			IsWay( const DynaStop_t &from, const DynaStop_t &to );
	bool			IsBlown( const DynaStop_t &stop ) const;
	void			BlameStop( const DynaStop_t *pFrom, const DynaStop_t &stop, bool bDied = false );
	bool			IsBadGround( const DynaStop_t &stop ) const;
	void			PraiseStop( const DynaStop_t &stop );

	virtual int		BlockCount( void );
	virtual bool	GetBlock( int iNth, DynaViewBlock_t &block );
	virtual int		GetSquares( int iBlock, DynaViewSquare_t *pSquares, int nMax );
	virtual int		GetHops( int iBlock, DynaViewHop_t *pHops, int nMax );
	virtual bool	Pick( const Vector &vecPoint, DynaViewPick_t &pick );
	virtual int		RouteCount( void );
	virtual int		GetRoute( int iNth, Vector *pPoints, int nMax );
	virtual void	GetStats( DynaStats_t &stats );
	void			PrintStats( void );
	void			PrintGap( const Vector &vecFrom, const Vector &vecTo );
	void			PrintAround( const Vector &vecPos );

private:
	friend class CDynameshReach;
	friend class CDynameshAreas;

	void			CountBots( void );
	void			Create( CBasePlayer *pBot );
	void			Destroy( void );
	void			ReadMover( CBasePlayer *pBot, DynaMover_t &mover );
	bool			DoSomeWork( double flUntil, bool bScanFirst );
	double			TimeToScan( double flPassed, bool bRush );

	void			ShowHop( int iHop, DynaViewHop_t &view );
	bool			SpreadOut( const Vector &vecFrom, bool bBackwards, CUtlVector< bool > &reached );

	void			ShowSquare( int iSquare, DynaViewSquare_t &view );
	Vector			ShapeCorner( int iSquare, int nSignX, int nSignY );
	float			GroundAt( const DynaSquare_t &square, float flX, float flY ) const;
	float			CornerGround( const DynaCorner_t &corner, float flX, float flY ) const;
	bool			CornerDown( const DynaCorner_t &corner, Vector &vecPoint ) const;
	Vector			CornerOut( const DynaCorner_t &corner, const Vector2D &vecFrom, const Vector2D &vecTo ) const;

	static inline int	ColumnOf( float fl )	{ return (int)( ( fl + MAX_COORD_INTEGER ) / DYNAMESH_SQUARE_SIZE ); }
	static inline float	MiddleOf( int n )		{ return ( n + 0.5f ) * DYNAMESH_SQUARE_SIZE - MAX_COORD_INTEGER; }
	static inline bool	InGrid( int nX, int nY )	{ return nX >= 0 && nY >= 0 && nX < DYNA_GRID_SIDE && nY < DYNA_GRID_SIDE; }
	inline DynaBlock_t *BlockAt( int nX, int nY )	{ return m_pBlocks[ ( nY / DYNA_BLOCK_SIDE ) * DYNA_BLOCKS_SIDE + nX / DYNA_BLOCK_SIDE ]; }
	inline int		FirstInColumn( int nX, int nY )
	{
		if ( !InGrid( nX, nY ) )
			return -1;
		const DynaBlock_t *pBlock = BlockAt( nX, nY );
		return pBlock ? pBlock->m_iFirst[ ( nY % DYNA_BLOCK_SIDE ) * DYNA_BLOCK_SIDE + nX % DYNA_BLOCK_SIDE ] : -1;
	}
	int				FindInColumn( int nX, int nY, float flZ, float flWithin );
	int				NewSquare( const Vector &vecPos, const DynaFloor_t &floor, bool bCrouch );
	void			RemoveSquare( int iSquare );
	void			Touched( const DynaSquare_t &square );
	void			Join( int iFrom, int iTo, int iSide, bool bLow );
	void			Part( int iSquare, int iSide );
	int				NewHop( int iFrom, int iTo, DynaWay_t nWay, const Vector &vecTakeOff, const Vector &vecLand, float flOverZ );
	void			RemoveHop( int iHop );
	void			PurgeGrid( void );

public:
	bool			IsBlocked( const Vector &vecFrom, const Vector &vecTo, float flNear );
	bool			FindLanding( const Vector &vecPos, CBaseEntity *&pOnto );
	bool			IsDeathBelow( const Vector &vecFrom, const Vector &vecTo );
	float			RoomTowards( const Vector &vecFrom, const Vector &vecSide );
	void			KeepOffBrink( DynaStop_t &stop );
	bool			FindFall( CBasePlayer *pBot, const Vector &vecGoal, float flMostHurt, DynaFall_t &fall );
	bool			SwimsAt( const Vector &vecPos ) const;
	bool			FitsDown( const Vector &vecFrom, float flToZ );
	bool			FitsDown( const Vector &vecFrom, float flToZ, Vector &vecMiddle, bool &bNarrow );
	float			SwimOut( void ) const;
	float			BottomOf( const Vector &vecPos );
	float			TopOf( const Vector &vecPos );
private:
	void			LookUp( const Vector &vecPos, float flWet, float &flCeiling, float &flSurface );
	bool			FloatsAt( const Vector &vecPos, float &flZ );
	void			TrySwimOut( int iSquare, int iSide, const Vector &vecWall );
	void			TryDive( int iSquare, int iSide );
	bool			CanClimbOut( const Vector &vecAt, const Vector &vecAhead, float flUp );
	void			Sweep( const Vector &vecFrom, const Vector &vecTo, float flHeight, trace_t &tr );
	bool			Fits( const Vector &vecPos, float flHeight );
	bool			CanSwim( const Vector &vecFrom, const Vector &vecTo );
	bool			Underfoot( const Vector &vecAt, float flDown, trace_t &tr );
	bool			FindTouch( const Vector &vecAt, Vector2D &vecTouch );
	bool			StepOnto( Vector &vecAt, Vector &vecNormal, float flBelow, bool bStay );
	void			MoveSquare( int iSquare, const Vector &vecAt, const Vector &vecNormal );
	float			Tilt( const Vector &vecNormal ) const;
	bool			IsFloor( const trace_t &tr ) const;
	bool			IsReal( const trace_t &tr );
	DynaWalk_t		Walk( Vector &vecPos, float flX, float flY, float flHeight, DynaFloor_t &floor );
	void			ExploreSide( int iSquare, int iSide );
	void			Arrive( int iSquare, int iSide, int iThere, const Vector &vecAt, const DynaFloor_t &floor, float flHeight );
	void			TryJump( int iSquare, int iSide, const Vector &vecWall );

	void			LookForPerches( void );
	void			LinkPerch( DynaPerch_t &perch );
	void			RemovePerch( int iPerch );
	void			PerchChanged( const DynaPerch_t &perch );
	bool			IsInPerch( const DynaPerch_t &perch, const Vector &vecPos ) const;
	bool			IsInPerch( const Vector &vecPos ) const;
	bool			IsInPerchOf( int iPlayer, const Vector &vecPos ) const;
	int				PerchUnder( int iPlayer, const Vector &vecPos ) const;
	Vector			BesidePerch( int iPlayer, const Vector &vecGoal, const Vector &vecFrom );
	float			FindWindow( Vector &vecUp, const Vector &vecAhead, float flFloor, float flFar );
	void			TryLeap( int iSquare, int nStepX, int nStepY, float flBelow, int nFirst = 2 );
	void			TryLeapAcross( int iSquare, int iSide );
	float			FurthestLeap( void ) const;
	void			LookForLeapsTo( const Vector &vecMins, const Vector &vecMaxs );
	bool			IsHole( const Vector &vecFrom, const Vector &vecTo, float flHeight, Vector *pMiddle = NULL );
	void			TryHole( int iSquare, const Vector &vecMiddle );
	void			TryHoleAtCorner( int iSquare, int iSide );
	bool			TryDoor( int iSquare, int iSide, bool bLow = false );
	bool			NewWayThrough( int iFrom, int iTo, const Vector &vecFrom, const Vector &vecTo, float flHeight );
	void			TryCorner( int iSquare, int iSide );
	void			Fall( const Vector &vecFrom, float flFromZ, float flHeight, trace_t &tr );
	void			TrySlide( int iSquare, int iSide );
	int				LandAt( const Vector &vecAt, const Vector &vecNormal );
	void			LookAtGround( int iSquare );
	bool			LooksLikeStairs( const Vector &vecPos, const Vector2D &vecAlong );

	void			StartScan( void );
	void			Queue( int iSquare, bool bFirst );
	bool			ScanNext( void );
	void			Explore( int iSquare );
	void			LinkLadders( void );
	void			LookForLadders( void );
	void			UnlinkLostLadders( void );
	void			LinkLadderAside( const Vector &vecBottom, const Vector &vecTop, int iHigh );
	bool			IsLadderClear( const Vector &vecBottom, const Vector &vecTop );
	void			UnlinkLadder( int iFrom, int iTo, DynaWay_t nWay = DYNA_LADDER );
	void			LinkWinds( void );
	void			UnlinkWind( const DynaWind_t &wind );
	bool			FindUpdraft( const DynaWind_t &wind, int iSquare, Vector &vecUnder, float &flLow );
	void			LookForRoof( DynaWind_t &wind, float flZ );
	bool			CellAt( const DynaWind_t &wind, const Vector &vecPos, int &nX, int &nY ) const;
	void			FloodRoof( const DynaWind_t &wind, const Vector &vecFrom, short nFar[DYNA_WIND_CELLS][DYNA_WIND_CELLS] ) const;
	int				LadderEnd( CBaseEntity *pLadder, const Vector &vecEnd, bool bSeed );
	void			FindSeeds( void );
	bool			SeedNext( void );

	void			StartTracking( void );
	void			StopTracking( void );
	void			Track( CBaseEntity *pEntity );
	void			LookForMoves( void );
	bool			IsNearDoor( const Vector &vecPos ) const;
	bool			IsLoose( CBaseEntity *pEntity ) const;
	void			LookForHurt( void );
	void			HurtChanged( const DynaHurt_t &hurt );
	int				HurtAt( const Vector &vecPos ) const;
	int				HurtIn( const Vector &vecMins, const Vector &vecMaxs ) const;
	void			AddWind( CBaseEntity *pEntity );
	void			LookForWind( void );
	void			WindMoved( const Vector &vecMins, const Vector &vecMaxs );
	int				BlownAt( const Vector &vecPos ) const;
	bool			RecheckNext( void );
	void			Recheck( int iSquare );

	bool			SearchSome( double flUntil );
	bool			StartSearch( CDynameshRoute *pRoute );
	void			SearchFrom( int iStart, bool bRuns, bool bForAir );
	void			FinishSearch( int iReached, bool bPartial );
	bool			IsBeside( int iSquare, const Vector &vecPoint );
	void			Reach( int iSquare, int iFrom, int iHop, float flCost, float flLong, float flNoAir );
	float			PriceOf( const DynaSquare_t &square ) const;
	float			TasteOf( int iSquare );
	float			Guess( const DynaSquare_t &square ) const;
	DynaNode_t		&Node( int iSquare );
	void			PurgeSearch( void );

	IDynameshHost	*m_pHost;
	bool			m_bActive;
	bool			m_bScanning;
	float			m_flNextCount;
	int				m_nBots;
	DynaMover_t		m_Mover;
	float			m_flLeap;			// flat ground
	int				m_nEdges;			// bit per side

	CDynaPool< DynaSquare_t, 10 >	m_Squares;
	CDynaPool< DynaHop_t, 9 >		m_Hops;
	DynaBlock_t		*m_pBlocks[ DYNA_BLOCKS_SIDE * DYNA_BLOCKS_SIDE ];
	CUtlVector< int >	m_UsedBlocks;
	int				m_nHopCount[DYNA_WAYS];

	CUtlVector< int >	m_Queue;		// from m_iQueue on
	int				m_iQueue;
	CUtlVector< int >	m_Later;		// far ends of huge areas, last
	int				m_nSeedLimit;	// 0 = no limit
	CUtlVector< int >	m_Again;
	int				m_iAgain;
	bool			m_bUrgent;
	CUtlVector< Vector >	m_Seeds;
	int				m_nLadderPasses;
	bool			m_bLaddersDue;
	unsigned int	m_nLaddersOn;		// checksum to see if any were added or switched off
	CUtlVector< DynaTurn_t >	m_LadderTurns;
	bool			m_bWindsDue;
	float			m_flNextWindLink;
	CDynaFilter		m_Filter;

	CUtlVector< DynaTracked_t >	m_Tracked;
	int				m_iTracked;
	unsigned char	m_nKind[NUM_ENT_ENTRIES];
	CUtlVector< int >	m_ChangedBlocks;
	CUtlVector< DynaHurt_t >	m_Hurt;
	float			m_flNextHurt;
	CUtlVector< DynaWind_t >	m_Winds;
	float			m_flNextWind;
	int				m_nWindStamp;
	unsigned int	m_nShapeStamp;			// goes up when squares or hops change
	CUtlVector< DynaPerch_t >	m_Perches;
	float			m_flNextPerch;

	CUtlVector< CDynameshRoute * >	m_Routes;
	CUtlVector< CDynameshRoute * >	m_Asking;
	CDynameshRoute	*m_pSearching;
	CUtlVector< CDynameshReach * >	m_Reaching;
	unsigned int	m_nSearch;
	int				m_iSearchGoal;
	int				m_iSearchNearest;
	int				m_iSearchStart;
	bool			m_bSearchRuns;		// in the wind and can't get out in time
	bool			m_bSearchCalm;
	float			m_flSearchBreath;
	float			m_flSearchHeld;			// how much of that is gone already
	bool			m_bSearchForAir;
	float			m_flSearchNearest;
	Vector			m_vecSearchGoal;
	CUtlVector< DynaOpen_t >	m_Open;
	DynaNode_t		*m_pNodes[256];
	int				m_nNodePages;

	double			m_flScanStarted;
	float			m_flScanTime;
	double			m_flScanCost;
	double			m_flTickCost;		// running average, ms
	double			m_flWorstTick;

	// real time, secs
	double			m_flThinkStarted;
	double			m_flThinkDone;
	double			m_flBetweenTicks;	// running average
	double			m_flOthersTake;		// running average
	double			m_flToSpare;
	float			m_flWorstReset;
	double			m_flSearchCost;
	double			m_flThisSearch;
	int				m_nSearches;
	int				m_nTraces;
	int				m_nMovedOver;			// landings that were beside what they're on
	bool			m_bNewFirst;
	int				m_nExplored;
	int				m_nMade[DYNA_WAYS];
	int				m_nMissed[DYNA_WAYS];
};

extern CDynamesh g_Dynamesh;

#endif // DYNAMESH_INTERNAL_H
