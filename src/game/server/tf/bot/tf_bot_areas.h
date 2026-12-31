// The places bots pick their goals and spots from. They're made of the Dynamesh,
// bots that can't use it get the navmesh's areas instead.

#ifndef TF_BOT_AREAS_H
#define TF_BOT_AREAS_H
#ifdef _WIN32
#pragma once
#endif

#include "nav_mesh/tf_nav_area.h"

class CTFBot;

// Works like a pointer to an area
class CTFBotArea
{
public:
	CTFBotArea( CTFNavArea *navArea = NULL ) : m_navArea( navArea ), m_place( -1 ), m_serial( 0 ), m_center( vec3_origin ) {}
	static CTFBotArea FromPlace( int place );

	const CTFBotArea *operator->( void ) const			{ return this; }
	explicit operator bool( void ) const				{ return m_navArea || Place() >= 0; }
	bool operator!( void ) const						{ return !m_navArea && Place() < 0; }
	bool operator==( const CTFBotArea &other ) const;
	bool operator!=( const CTFBotArea &other ) const	{ return !( *this == other ); }

	CTFNavArea *GetNavArea( void ) const				{ return m_navArea; }
	CTFNavArea *FindNavArea( void ) const;				// the closest one, for scripts
	int Place( void ) const;							// -1 if it's not on the Dynamesh

	int GetID( void ) const;
	Vector GetCenter( void ) const;
	Vector GetRandomPoint( void ) const;
	float GetSizeX( void ) const;
	float GetSizeY( void ) const;
	void GetClosestPointOnArea( const Vector &pos, Vector *close ) const;
	bool Contains( const Vector &pos ) const;
	bool FindHidingSpot( Vector *spot ) const;
	void CollectAdjacentAreas( CUtlVector< CTFBotArea > *areas ) const;

	bool HasAttributeTF( int flags ) const;
	bool IsBlocked( int team ) const;
	bool IsHarsh( void ) const;							// under water, or it hurts to be there

	float GetIncursionDistance( int team ) const;		// how far it is from the team's spawn room, -1 if they can't get here
	bool IsReachableByTeam( int team ) const			{ return GetIncursionDistance( team ) >= 0.0f; }
	void CollectEnemyInvasionAreas( int myTeam, CUtlVector< CTFBotArea > *areas ) const;		// where enemies come into view

	bool IsPotentiallyVisible( const CTFBotArea &other ) const;
	bool IsCompletelyVisible( const CTFBotArea &other ) const;
	bool IsPotentiallyVisibleToTeam( int team ) const;
	void CollectVisibleAreas( float range, CUtlVector< CTFBotArea > *areas ) const;

	float GetCombatIntensity( void ) const;
	bool IsInCombat( void ) const						{ return GetCombatIntensity() > 0.01f; }

private:
	CTFNavArea *m_navArea;
	mutable int m_place;
	mutable int m_serial;
	Vector m_center;
};

struct CTFBotAreaNearby
{
	CTFBotArea m_area;
	float m_travel;
};

bool TFBotAreas_IsMeshDone( void );

// for things all bots share
int TFBotAreas_ListID( void );				// changes when there are new ones
int TFBotAreas_Count( void );
CTFBotArea TFBotAreas_Get( int i );

// a random one that sees 'from', takes the others out
CTFBotArea TFBotAreas_PickVisible( CUtlVector< CTFBotArea > *areas, const CTFBotArea &from );

void TFBotAreas_OnCombat( const Vector &pos, int times );

// for the Dynamesh's host
int TFBotAreas_KindOf( const Vector &pos );
void TFBotAreas_StartTasting( CTFBot *bot );
float TFBotAreas_TasteOf( int routeType, int square, unsigned short serial );		// -1 = keep out

#endif // TF_BOT_AREAS_H
