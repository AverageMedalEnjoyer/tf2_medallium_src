// Shared between the server and the client view. The view reads server memory, nothing is networked.

#ifndef DYNAMESH_SHARED_H
#define DYNAMESH_SHARED_H
#ifdef _WIN32
#pragma once
#endif

#include "mathlib/vector.h"

// Same width as a player, the mesh relies on that.
#define DYNAMESH_SQUARE_SIZE	32.0f

enum DynaGround_t
{
	DYNA_FLAT = 0,
	DYNA_SLOPE,
	DYNA_STAIRS,
	DYNA_CROUCH,
	DYNA_HURT,
	DYNA_WATER,
	DYNA_UNDERWATER,	// no air

	DYNA_GROUNDS
};

enum DynaWay_t
{
	DYNA_WALK = 0,
	DYNA_JUMP,
	DYNA_DUCKJUMP,		// crouch jump
	DYNA_DROP,			// one way
	DYNA_LADDER,
	DYNA_DOOR,			// closed, but bots can open it
	DYNA_WIND,			// updraft
	DYNA_SWIM,			// out of the water, or under something

	DYNA_WAYS
};

struct DynaViewSquare_t
{
	Vector			m_vecCorner[4];
	unsigned char	m_nGround;		// DynaGround_t
};

struct DynaViewHop_t
{
	Vector			m_vecPoint[4];	// from, up, across, down
	unsigned char	m_nWay;			// DynaWay_t
};

// info for the square under the crosshair
struct DynaViewPick_t
{
	enum { MAX_HOPS = 12 };

	int					m_iSquare;
	DynaViewSquare_t	m_Square;
	Vector				m_vecPos;
	Vector				m_vecNext[4];
	int					m_nNext;
	DynaViewHop_t		m_Hop[MAX_HOPS];
	int					m_nHops;
	int					m_nHopsIn;
	int					m_nTrouble;		// times bots failed to get here
	bool				m_bSwims;
	bool				m_bNoAir;
};

#define DYNAMESH_MAX_BLOCKS		4096

struct DynaViewBlock_t
{
	int				m_iBlock;		// < DYNAMESH_MAX_BLOCKS
	unsigned int	m_nStamp;		// changes on any update
	int				m_nSquares;
	Vector			m_vecMins;
	Vector			m_vecMaxs;
};

struct DynaStats_t
{
	bool	m_bActive;
	bool	m_bScanning;
	int		m_nBots;
	int		m_nSquares;
	int		m_nWaiting;
	int		m_nHops[DYNA_WAYS];
	int		m_nTracked;
	int		m_nRoutes;
	int		m_nBytes;
	float	m_flScanTime;		// secs
	float	m_flScanCost;		// ms
	float	m_flAverage;
	float	m_flWorst;
	float	m_flRouteCost;
};

#define DYNAMESH_VIEW_INTERFACE		"DynameshView004"

abstract_class IDynameshView
{
public:
	virtual int		BlockCount( void ) = 0;
	virtual bool	GetBlock( int iNth, DynaViewBlock_t &block ) = 0;

	// return the number written
	virtual int		GetSquares( int iBlock, DynaViewSquare_t *pSquares, int nMax ) = 0;
	virtual int		GetHops( int iBlock, DynaViewHop_t *pHops, int nMax ) = 0;

	virtual bool	Pick( const Vector &vecPoint, DynaViewPick_t &pick ) = 0;

	virtual int		RouteCount( void ) = 0;
	virtual int		GetRoute( int iNth, Vector *pPoints, int nMax ) = 0;

	virtual void	GetStats( DynaStats_t &stats ) = 0;
};

#endif // DYNAMESH_SHARED_H
