// The places bots pick their goals and spots from

#include "cbase.h"
#include "tf_bot.h"
#include "tf_bot_areas.h"
#include "dynamesh/dynamesh.h"
#include "nav_mesh/tf_nav_mesh.h"
#include "func_respawnroom.h"
#include "team_control_point.h"
#include "team_control_point_master.h"
#include "trigger_area_capture.h"
#include "tf_obj_sentrygun.h"
#include "nav_entities.h"
#include "doors.h"
#include "igamesystem.h"
#include "utlpriorityqueue.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

extern ConVar tf_bot_use_dynamesh;
extern ConVar tf_nav_combat_build_rate;
extern ConVar tf_nav_combat_decay_rate;
extern ConVar tf_nav_in_combat_range;

static const double kFirstListTime = 0.002;
static const double kListTime = 0.0004;
static const double kLookTime = 0.0003;
static const float kTimeBetweenLists = 10.0f;
static const float kFarthestSight = 5000.0f;
static const float kSmallPlace = 100.0f;
static const float kEyes = 0.75f * HumanHeight;
static const int kMostRemembered = 8192;
static const int kZones = 1000;

static inline int TeamSlot( int team )		{ return ( team == TF_TEAM_RED ) ? 0 : ( team == TF_TEAM_BLUE ) ? 1 : -1; }

struct Place_t
{
	Vector			m_corner[4];		// low x low y, high x low y, low x high y, high x high y
	Vector			m_center;
	int				m_kind;
	int				m_serial;
	int				m_attributes;
	int				m_danger;
	int				m_costs;			// bit per func_nav_cost
	int				m_firstOut, m_outs;
	int				m_firstIn, m_ins;
	float			m_from[2];
	float			m_combat;
	float			m_combatTime;
	CUtlVector< int >	m_invasion[2];
	bool			m_isInvasionKnown[2];
	bool			m_isClosedTo[2];
	bool			m_isNavBlockedTo[2];
	bool			m_isUsed;
	bool			m_isHarsh;

	float GetZ( float x, float y ) const
	{
		const float u = clamp( ( x - m_corner[0].x ) / MAX( 1.0f, m_corner[3].x - m_corner[0].x ), 0.0f, 1.0f );
		const float v = clamp( ( y - m_corner[0].y ) / MAX( 1.0f, m_corner[3].y - m_corner[0].y ), 0.0f, 1.0f );
		return ( 1.0f - v ) * Lerp( u, m_corner[0].z, m_corner[1].z ) + v * Lerp( u, m_corner[2].z, m_corner[3].z );
	}

	Vector ClosestTo( const Vector &pos ) const
	{
		const float x = clamp( pos.x, m_corner[0].x, m_corner[3].x ), y = clamp( pos.y, m_corner[0].y, m_corner[3].y );
		return Vector( x, y, GetZ( x, y ) );
	}

	bool IsSame( const DynaArea_t &area ) const
	{
		return m_kind == area.m_nKind && m_corner[0].DistToSqr( area.m_vecCorner[0] ) < 4.0f && m_corner[3].DistToSqr( area.m_vecCorner[3] ) < 4.0f;
	}
};

struct PlaceLink_t
{
	int				m_place;
	float			m_up;
	float			m_length;
};

class CTraceFilterSight : public CTraceFilter
{
public:
	virtual bool ShouldHitEntity( IHandleEntity *pHandleEntity, int contentsMask )
	{
		CBaseEntity *pEntity = EntityFromEntityHandle( pHandleEntity );
		return !pEntity || pEntity->IsWorld() || ( pEntity->IsBSPModel() && pEntity->IsSolid() && !pEntity->IsBaseObject() && !dynamic_cast< CBaseDoor * >( pEntity ) );
	}
};

class CTFBotAreas : public CAutoGameSystemPerFrame, public CGameEventListener
{
public:
	CTFBotAreas() : CAutoGameSystemPerFrame( "CTFBotAreas" ) { Forget(); }

	virtual bool	Init( void );
	virtual void	LevelInitPreEntity( void )			{ Forget(); }
	virtual void	LevelShutdownPreEntity( void )		{ Forget(); }
	virtual void	FrameUpdatePostEntityThink( void );
	virtual void	FireGameEvent( IGameEvent *event );

	bool			IsReady( void ) const				{ return m_listID > 0 && Dynamesh_IsActive(); }
	bool			IsMapped( void ) const				{ return m_isMapped && Dynamesh_IsActive(); }
	int				ListID( void ) const				{ return m_listID; }
	int				Count( void ) const					{ return m_places.Count(); }
	bool			IsPlace( int i, int serial ) const	{ return m_places.IsValidIndex( i ) && m_places[i].m_isUsed && m_places[i].m_serial == serial; }
	const Place_t	&Get( int i ) const					{ return m_places[i]; }

	int				At( const Vector &pos, float maxDistance );
	int				Nearest( const Vector &pos, float maxDistance ) const;
	int				OfPlayer( CBasePlayer *player );
	int				OfSquare( int square, unsigned short serial ) const;
	int				KindOf( const Vector &pos ) const;

	enum { SEES_NOTHING = 1, SEES_SOME, SEES_MIDDLE };
	int				Sees( int a, int b );
	const CUtlVector< int >	&Invasion( int home, int slot );		// empty until it's worked out
	void			CollectNextTo( int place, CUtlVector< int > *places ) const;
	bool			FindHidingSpot( int place, Vector *spot ) const;

	// everywhere within reach, closest first. See TravelTo().
	const CUtlVector< int >	&Spread( const CUtlVector< int > &from, float maxTravel, float maxUp, float maxDown, int slot = -1, int stopAt = -1 );
	float			TravelTo( int place ) const			{ return ( m_costStamp[place] == m_stamp ) ? m_cost[place] : -1.0f; }

	void			CollectPoint( int point, CUtlVector< int > *places, int *middle );
	void			CollectExits( int slot, bool isOutside, CUtlVector< int > *places ) const;
	void			OnCombat( const Vector &pos, int times );

	void			StartTasting( CTFBot *bot );
	float			TasteOf( int routeType, int square, unsigned short serial ) const;

private:
	struct Zone_t
	{
		CHandle< CBaseEntity >	m_entity;
		Vector					m_mins, m_maxs;
	};
	struct Sentry_t
	{
		CHandle< CBaseObject >	m_object;
		Vector					m_pos;
		int						m_team;
		int						m_next;
	};
	struct Open_t
	{
		int		m_place;
		float	m_cost;
	};
	static bool		IsLater( const Open_t &a, const Open_t &b )		{ return a.m_cost > b.m_cost; }

	void			Forget( void );
	void			StartList( void );
	void			TakeList( void );
	void			LinkUp( void );
	int				LookAtSpawns( void ) const;
	void			Refresh( void );
	void			FloodFrom( int slot );
	void			UpdateSentries( double until );
	void			WorkOutInvasion( double until );
	int				LookBetween( int a, int b );
	bool			IsClear( const Vector &from, const Vector &to ) const;

	CDynameshAreas				m_lists[2];
	int							m_list;
	bool						m_isMapped;			// the list still fits the mesh
	int							m_listID;
	unsigned int				m_listedStamp;
	float						m_nextList;
	CUtlVector< int >			m_ids;				// list index -> place

	CUtlVector< Place_t >		m_places;
	CUtlVector< PlaceLink_t >	m_out, m_in;
	CUtlVector< Zone_t >		m_rooms, m_zones;
	CUtlVector< CHandle< CFuncNavCost > >	m_costEntities;
	int							m_spawns;
	float						m_nextLook;

	CUtlVector< byte >			m_seen;				// 2 bits per pair
	int							m_seenSide;
	int							m_pvsPlace;
	byte						m_pvs[ MAX_MAP_CLUSTERS / 8 ];
	CUtlVector< int >			m_invasionAsked;	// 2 * place + slot, last one first
	CUtlVector< int >			m_invasionTodo;
	CUtlVector< byte >			m_invasionMarks;	// 0 = not looked at, 1 = visible, 2 and up = hidden
	int							m_invasionNext;

	CUtlVector< float >			m_cost;
	CUtlVector< int >			m_costStamp;
	CUtlVector< int >			m_reached;
	int							m_stamp;

	int							m_playerPlace[ MAX_PLAYERS + 1 ];
	float						m_playerLook[ MAX_PLAYERS + 1 ];
	CUtlVector< Sentry_t >		m_sentries;

	int							m_tasteSlot;
	float						m_tasteCosts[32];
	bool						m_hasTasteCosts;
	CUtlVector< int >			m_teammates;
};

static CTFBotAreas s_Areas;


//---------------------------------------------------------------------------------------------
bool CTFBotAreas::Init( void )
{
	ListenForGameEvent( "teamplay_setup_finished" );
	ListenForGameEvent( "teamplay_point_captured" );
	ListenForGameEvent( "teamplay_point_unlocked" );
	return true;
}


//---------------------------------------------------------------------------------------------
// something probably opened
void CTFBotAreas::FireGameEvent( IGameEvent *event )
{
	m_nextList = MIN( m_nextList, gpGlobals->curtime + 2.0f );
	m_seen.Purge();
	m_seenSide = 0;
}


//---------------------------------------------------------------------------------------------
void CTFBotAreas::Forget( void )
{
	m_lists[0].Clear();
	m_lists[1].Clear();
	m_list = 0;
	m_isMapped = false;
	m_listID = 0;
	m_listedStamp = 0;
	m_nextList = 0.0f;
	m_ids.Purge();
	m_places.Purge();
	m_out.Purge();
	m_in.Purge();
	m_rooms.Purge();
	m_zones.Purge();
	m_costEntities.Purge();
	m_spawns = 0;
	m_nextLook = 0.0f;
	m_seen.Purge();
	m_seenSide = 0;
	m_pvsPlace = -1;
	m_invasionAsked.Purge();
	m_invasionTodo.Purge();
	m_invasionMarks.Purge();
	m_invasionNext = 0;
	m_cost.Purge();
	m_costStamp.Purge();
	m_reached.Purge();
	m_stamp = 0;
	for ( int i = 0; i < ARRAYSIZE( m_playerPlace ); ++i )
	{
		m_playerPlace[i] = -1;
		m_playerLook[i] = 0.0f;
	}
	m_sentries.Purge();
	m_tasteSlot = -1;
	m_hasTasteCosts = false;
	m_teammates.Purge();
}


//---------------------------------------------------------------------------------------------
void CTFBotAreas::FrameUpdatePostEntityThink( void )
{
	if ( !Dynamesh_IsActive() )
	{
		if ( m_listID )
		{
			Forget();
		}
		return;
	}

	if ( Dynamesh_ShapeStamp() < m_listedStamp )
	{
		// new round, the old places are good enough until it's done
		m_lists[ 1 - m_list ].Clear();
		m_isMapped = false;
		m_listedStamp = 0;
		m_invasionAsked.RemoveAll();
		m_invasionTodo.RemoveAll();
	}

	CDynameshAreas &next = m_lists[ 1 - m_list ];
	if ( next.IsWorking() )
	{
		if ( next.Work( Plat_FloatTime() + ( m_isMapped ? kListTime : kFirstListTime ) ) )
		{
			TakeList();
		}
	}
	else if ( Dynamesh_IsComplete() && ( !m_isMapped || ( gpGlobals->curtime >= m_nextList && Dynamesh_ShapeStamp() != m_listedStamp && Dynamesh_IsUpToDate() ) ) )
	{
		StartList();
	}

	if ( !m_listID )
		return;

	if ( gpGlobals->curtime >= m_nextLook )
	{
		m_nextLook = gpGlobals->curtime + 0.5f;
		if ( LookAtSpawns() != m_spawns )
		{
			Refresh();
			m_nextList = MIN( m_nextList, gpGlobals->curtime + 2.0f );
		}
	}

	UpdateSentries( Plat_FloatTime() + kLookTime );
	WorkOutInvasion( Plat_FloatTime() + kLookTime );
}


//---------------------------------------------------------------------------------------------
void CTFBotAreas::StartList( void )
{
	m_listedStamp = Dynamesh_ShapeStamp();
	m_nextList = gpGlobals->curtime + kTimeBetweenLists;

	if ( !m_isMapped || !m_rooms.Count() )
	{
		m_rooms.RemoveAll();
		m_zones.RemoveAll();
		for ( int i = 0; i < IFuncRespawnRoomAutoList::AutoList().Count(); ++i )
		{
			Zone_t &room = m_rooms[ m_rooms.AddToTail() ];
			room.m_entity = static_cast< CFuncRespawnRoom * >( IFuncRespawnRoomAutoList::AutoList()[i] );
			room.m_entity->CollisionProp()->WorldSpaceAABB( &room.m_mins, &room.m_maxs );
		}
		for ( int i = 0; i < ITriggerAreaCaptureAutoList::AutoList().Count(); ++i )
		{
			// not the one on a cart
			CTriggerAreaCapture *trigger = static_cast< CTriggerAreaCapture * >( ITriggerAreaCaptureAutoList::AutoList()[i] );
			if ( trigger->GetMoveParent() )
				continue;

			Zone_t &zone = m_zones[ m_zones.AddToTail() ];
			zone.m_entity = trigger;
			trigger->CollisionProp()->WorldSpaceAABB( &zone.m_mins, &zone.m_maxs );
			zone.m_mins.z -= HalfHumanHeight;
			zone.m_maxs.z += HalfHumanHeight;
		}
	}

	CUtlVector< Vector > starts;
	static const char *objectives[] = { "team_control_point", "item_teamflag", "func_capturezone", "func_passtime_goal" };
	for ( int i = 0; i < ARRAYSIZE( objectives ); ++i )
	{
		for ( CBaseEntity *entity = NULL; ( entity = gEntList.FindEntityByClassname( entity, objectives[i] ) ) != NULL; )
		{
			starts.AddToTail( entity->WorldSpaceCenter() );
		}
	}
	for ( int i = 0; i < ITFTeamSpawnAutoList::AutoList().Count(); ++i )
	{
		starts.AddToTail( static_cast< CTFTeamSpawn * >( ITFTeamSpawnAutoList::AutoList()[i] )->GetAbsOrigin() );
	}
	for ( int i = 1; i <= gpGlobals->maxClients; ++i )
	{
		CBasePlayer *player = UTIL_PlayerByIndex( i );
		if ( player && player->IsAlive() && !player->IsObserver() )
		{
			starts.AddToTail( player->GetAbsOrigin() );
		}
	}
	m_lists[ 1 - m_list ].Start( starts );
}


//---------------------------------------------------------------------------------------------
// Places that are still the same stay, so bots don't have to pick again
void CTFBotAreas::TakeList( void )
{
	const CDynameshAreas &list = m_lists[ 1 - m_list ];
	if ( !list.m_Areas.Count() )
		return;

	const int buckets = 1024;
	int first[ buckets ];
	for ( int i = 0; i < buckets; ++i )
	{
		first[i] = -1;
	}
	#define BUCKET( corner ) ( ( (unsigned int)RoundFloatToInt( (corner).x / 32.0f ) * 73856093u ^ (unsigned int)RoundFloatToInt( (corner).y / 32.0f ) * 19349663u ) % buckets )

	CUtlVector< int > nextInBucket, spare;
	CUtlVector< bool > isKept;
	nextInBucket.SetCount( m_places.Count() );
	isKept.SetCount( m_places.Count() );
	FOR_EACH_VEC( m_places, i )
	{
		isKept[i] = false;
		if ( m_places[i].m_isUsed )
		{
			const int bucket = BUCKET( m_places[i].m_corner[0] );
			nextInBucket[i] = first[ bucket ];
			first[ bucket ] = i;
		}
	}

	m_ids.SetCount( list.m_Areas.Count() );
	FOR_EACH_VEC( list.m_Areas, i )
	{
		int place = first[ BUCKET( list.m_Areas[i].m_vecCorner[0] ) ];
		while ( place >= 0 && ( isKept[ place ] || !m_places[ place ].IsSame( list.m_Areas[i] ) ) )
		{
			place = nextInBucket[ place ];
		}
		m_ids[i] = place;
		if ( place >= 0 )
		{
			isKept[ place ] = true;
		}
	}
	#undef BUCKET

	FOR_EACH_VEC_BACK( m_places, i )
	{
		if ( isKept[i] )
			continue;

		if ( m_places[i].m_isUsed )
		{
			m_places[i].m_isUsed = false;
			++m_places[i].m_serial;
		}
		spare.AddToTail( i );
	}

	const bool isNewMesh = !m_isMapped;
	if ( isNewMesh )
	{
		m_seen.Purge();
		m_seenSide = 0;
	}

	int fresh = 0;
	FOR_EACH_VEC( list.m_Areas, i )
	{
		const DynaArea_t &area = list.m_Areas[i];
		if ( m_ids[i] < 0 )
		{
			++fresh;
			if ( spare.Count() )
			{
				m_ids[i] = spare.Tail();
				spare.RemoveMultipleFromTail( 1 );
			}
			else
			{
				m_ids[i] = m_places.AddToTail();
				m_places.Tail().m_serial = 1;
			}

			Place_t &place = m_places[ m_ids[i] ];
			place.m_isUsed = true;
			place.m_kind = area.m_nKind;
			place.m_combat = place.m_combatTime = 0.0f;
			place.m_danger = 0;
			for ( int j = 0; j < 4; ++j )
			{
				place.m_corner[j] = area.m_vecCorner[j];
			}
			place.m_center = 0.25f * ( place.m_corner[0] + place.m_corner[1] + place.m_corner[2] + place.m_corner[3] );

			for ( int j = 0; j < m_seenSide && m_ids[i] < m_seenSide; ++j )
			{
				const int a = MIN( j, m_ids[i] ), b = MAX( j, m_ids[i] );
				m_seen[ ( a * m_seenSide + b ) >> 2 ] &= ~( 3 << ( 2 * ( b & 3 ) ) );
			}
		}
		m_places[ m_ids[i] ].m_isHarsh = area.m_bHurt || area.m_bSwims;
	}

	m_list = 1 - m_list;
	m_isMapped = true;
	m_pvsPlace = -1;
	LinkUp();
	Refresh();
	for ( int i = 0; i < ARRAYSIZE( m_playerPlace ); ++i )
	{
		m_playerPlace[i] = -1;
		m_playerLook[i] = 0.0f;
	}
	m_sentries.Purge();
	FOR_EACH_VEC( m_places, i )
	{
		m_places[i].m_danger = 0;
	}
	if ( isNewMesh )
	{
		++m_listID;
	}
	DevMsg( "dynamesh: %d places for the bots to pick from, %d of them new\n", list.m_Areas.Count(), fresh );
}


//---------------------------------------------------------------------------------------------
void CTFBotAreas::LinkUp( void )
{
	const CDynameshAreas &list = m_lists[ m_list ];
	m_out.RemoveAll();
	m_out.EnsureCapacity( list.m_Links.Count() );
	FOR_EACH_VEC( m_places, i )
	{
		m_places[i].m_firstOut = m_places[i].m_outs = m_places[i].m_firstIn = m_places[i].m_ins = 0;
	}
	FOR_EACH_VEC( list.m_Areas, i )
	{
		Place_t &place = m_places[ m_ids[i] ];
		place.m_firstOut = m_out.Count();
		for ( int j = list.m_Areas[i].m_iFirstLink; j >= 0; j = list.m_Links[j].m_iNext )
		{
			const int to = m_ids[ list.m_Links[j].m_iTo ];
			const PlaceLink_t link = { to, list.m_Links[j].m_flUp, ( m_places[to].m_center - place.m_center ).Length() };
			m_out.AddToTail( link );
			++m_places[to].m_ins;
		}
		place.m_outs = m_out.Count() - place.m_firstOut;
	}

	int total = 0;
	FOR_EACH_VEC( m_places, i )
	{
		m_places[i].m_firstIn = total;
		total += m_places[i].m_ins;
		m_places[i].m_ins = 0;
	}
	m_in.SetCount( total );
	FOR_EACH_VEC( m_places, i )
	{
		for ( int j = 0; j < m_places[i].m_outs; ++j )
		{
			const PlaceLink_t &link = m_out[ m_places[i].m_firstOut + j ];
			Place_t &to = m_places[ link.m_place ];
			const PlaceLink_t back = { i, -link.m_up, link.m_length };
			m_in[ to.m_firstIn + to.m_ins++ ] = back;
		}
	}

	m_cost.SetCount( m_places.Count() );
	m_costStamp.SetCount( m_places.Count() );
	FOR_EACH_VEC( m_costStamp, i )
	{
		m_costStamp[i] = 0;
	}
	m_stamp = 0;
}


//---------------------------------------------------------------------------------------------
// something that changes when a team spawns elsewhere
int CTFBotAreas::LookAtSpawns( void ) const
{
	int hash = 1;
	FOR_EACH_VEC( m_rooms, i )
	{
		CFuncRespawnRoom *room = static_cast< CFuncRespawnRoom * >( m_rooms[i].m_entity.Get() );
		const bool isOpen = room && room->GetActive() && !room->m_bDisabled;
		hash = hash * 5 + ( isOpen ? 1 + ( room->HasEnabledSpawn( TF_TEAM_RED ) ? 1 : 0 ) + ( room->HasEnabledSpawn( TF_TEAM_BLUE ) ? 2 : 0 ) : 0 );
	}
	for ( int i = 0; i < ITFTeamSpawnAutoList::AutoList().Count(); ++i )
	{
		CTFTeamSpawn *spawn = static_cast< CTFTeamSpawn * >( ITFTeamSpawnAutoList::AutoList()[i] );
		hash = hash * 7 + ( spawn->IsDisabled() || !spawn->IsTriggered( NULL ) ? 0 : spawn->GetTeamNumber() );
	}
	for ( CBaseEntity *entity = NULL; ( entity = gEntList.FindEntityByClassname( entity, "func_nav_blocker" ) ) != NULL; )
	{
		CFuncNavBlocker *blocker = static_cast< CFuncNavBlocker * >( entity );
		hash = hash * 5 + ( blocker->IsBlockingNav( TF_TEAM_RED ) ? 1 : 0 ) + ( blocker->IsBlockingNav( TF_TEAM_BLUE ) ? 2 : 0 );
	}
	return hash;
}


//---------------------------------------------------------------------------------------------
void CTFBotAreas::Refresh( void )
{
	m_spawns = LookAtSpawns();
	m_invasionAsked.RemoveAll();
	m_invasionTodo.RemoveAll();
	m_costEntities.RemoveAll();
	static const char *costs[] = { "func_nav_avoid", "func_nav_prefer" };
	for ( int i = 0; i < ARRAYSIZE( costs ); ++i )
	{
		for ( CBaseEntity *entity = NULL; ( entity = gEntList.FindEntityByClassname( entity, costs[i] ) ) != NULL && m_costEntities.Count() < ARRAYSIZE( m_tasteCosts ); )
		{
			m_costEntities.AddToTail( static_cast< CFuncNavCost * >( entity ) );
		}
	}

	CUtlVector< int > openTo;
	FOR_EACH_VEC( m_rooms, i )
	{
		CFuncRespawnRoom *room = static_cast< CFuncRespawnRoom * >( m_rooms[i].m_entity.Get() );
		const bool isOpen = room && room->GetActive() && !room->m_bDisabled;
		openTo.AddToTail( isOpen ? ( room->HasEnabledSpawn( TF_TEAM_RED ) ? 1 : 0 ) | ( room->HasEnabledSpawn( TF_TEAM_BLUE ) ? 2 : 0 ) : 3 | 4 );
	}

	const int inRoom = TF_NAV_SPAWN_ROOM_RED | TF_NAV_SPAWN_ROOM_BLUE;
	FOR_EACH_VEC( m_places, i )
	{
		Place_t &place = m_places[i];
		if ( !place.m_isUsed )
			continue;

		place.m_attributes = 0;
		place.m_isClosedTo[0] = place.m_isClosedTo[1] = place.m_isNavBlockedTo[0] = place.m_isNavBlockedTo[1] = false;
		if ( place.m_kind >= kZones )
		{
			place.m_attributes = TF_NAV_CONTROL_POINT;
		}
		else if ( place.m_kind > 0 )
		{
			const int open = openTo[ place.m_kind - 1 ];
			place.m_attributes = ( open & 4 ) ? 0 : ( ( open & 1 ) ? TF_NAV_SPAWN_ROOM_RED : 0 ) | ( ( open & 2 ) ? TF_NAV_SPAWN_ROOM_BLUE : 0 );
			place.m_isClosedTo[0] = !( open & 1 );
			place.m_isClosedTo[1] = !( open & 2 );
		}

		bool isBlocked[ MAX_NAV_TEAMS ];
		if ( CFuncNavBlocker::CalculateBlocked( isBlocked, place.m_center - Vector( 16, 16, 0 ), place.m_center + Vector( 16, 16, HumanHeight ) ) )
		{
			place.m_isNavBlockedTo[0] = isBlocked[ TF_TEAM_RED % MAX_NAV_TEAMS ];
			place.m_isNavBlockedTo[1] = isBlocked[ TF_TEAM_BLUE % MAX_NAV_TEAMS ];
			place.m_isClosedTo[0] |= place.m_isNavBlockedTo[0];
			place.m_isClosedTo[1] |= place.m_isNavBlockedTo[1];
		}

		place.m_costs = 0;
		FOR_EACH_VEC( m_costEntities, j )
		{
			Extent extent;
			extent.Init( m_costEntities[j].Get() );
			if ( extent.Contains( place.m_center + Vector( 0, 0, 1 ) ) || extent.Contains( place.m_center + Vector( 0, 0, HalfHumanHeight ) ) )
			{
				place.m_costs |= 1 << j;
			}
		}

		for ( int slot = 0; slot < 2; ++slot )
		{
			place.m_invasion[ slot ].RemoveAll();
			place.m_isInvasionKnown[ slot ] = false;
		}
	}
	FOR_EACH_VEC( m_places, i )
	{
		Place_t &place = m_places[i];
		for ( int j = 0; j < place.m_outs && place.m_isUsed && ( place.m_attributes & inRoom ); ++j )
		{
			if ( !( m_places[ m_out[ place.m_firstOut + j ].m_place ].m_attributes & inRoom ) )
			{
				place.m_attributes |= TF_NAV_SPAWN_ROOM_EXIT;
				break;
			}
		}
	}

	FloodFrom( 0 );
	FloodFrom( 1 );

	// A gate is still in the way: they'll come from the other side
	float farthest[2] = { 0.0f, 0.0f };
	FOR_EACH_VEC( m_places, i )
	{
		farthest[0] = MAX( farthest[0], m_places[i].m_from[0] );
		farthest[1] = MAX( farthest[1], m_places[i].m_from[1] );
	}
	FOR_EACH_VEC( m_places, i )
	{
		Place_t &place = m_places[i];
		const float from[2] = { place.m_from[0], place.m_from[1] };
		for ( int slot = 0; slot < 2; ++slot )
		{
			if ( from[ slot ] < 0.0f && from[ 1 - slot ] >= 0.0f && !place.m_isClosedTo[ slot ] )
			{
				place.m_from[ slot ] = farthest[ slot ] + farthest[ 1 - slot ] - from[ 1 - slot ];
			}
		}
	}
}


//---------------------------------------------------------------------------------------------
void CTFBotAreas::FloodFrom( int slot )
{
	const int team = slot ? TF_TEAM_BLUE : TF_TEAM_RED;
	CUtlVector< int > from;
	for ( int pass = 0; pass < 2 && !from.Count(); ++pass )
	{
		for ( int i = 0; i < ITFTeamSpawnAutoList::AutoList().Count(); ++i )
		{
			CTFTeamSpawn *spawn = static_cast< CTFTeamSpawn * >( ITFTeamSpawnAutoList::AutoList()[i] );
			if ( spawn->GetTeamNumber() != team || spawn->IsDisabled() || !spawn->IsTriggered( NULL ) )
				continue;

			const int place = At( spawn->GetAbsOrigin(), 96.0f );
			if ( place >= 0 && from.Find( place ) < 0 && ( pass || ( m_places[ place ].m_attributes & ( TF_NAV_SPAWN_ROOM_RED | TF_NAV_SPAWN_ROOM_BLUE ) ) ) )
			{
				from.AddToTail( place );
			}
		}
	}

	Spread( from, FLT_MAX, FLT_MAX, FLT_MAX, slot );
	FOR_EACH_VEC( m_places, i )
	{
		m_places[i].m_from[ slot ] = m_places[i].m_isUsed ? TravelTo( i ) : -1.0f;
	}
}


//---------------------------------------------------------------------------------------------
const CUtlVector< int > &CTFBotAreas::Spread( const CUtlVector< int > &from, float maxTravel, float maxUp, float maxDown, int slot, int stopAt )
{
	m_reached.RemoveAll();
	++m_stamp;

	CUtlPriorityQueue< Open_t > open( 0, 256, IsLater );
	FOR_EACH_VEC( from, i )
	{
		m_cost[ from[i] ] = 0.0f;
		m_costStamp[ from[i] ] = m_stamp;
		const Open_t start = { from[i], 0.0f };
		open.Insert( start );
	}

	while ( open.Count() )
	{
		const Open_t here = open.ElementAtHead();
		open.RemoveAtHead();
		if ( here.m_cost > m_cost[ here.m_place ] )
			continue;

		m_reached.AddToTail( here.m_place );
		if ( here.m_place == stopAt )
			break;

		const Place_t &place = m_places[ here.m_place ];
		for ( int i = 0; i < place.m_outs; ++i )
		{
			const PlaceLink_t &link = m_out[ place.m_firstOut + i ];
			const float cost = here.m_cost + link.m_length;
			if ( cost > maxTravel || link.m_up > maxUp || link.m_up < -maxDown || ( m_costStamp[ link.m_place ] == m_stamp && m_cost[ link.m_place ] <= cost ) )
				continue;
			if ( slot >= 0 && m_places[ link.m_place ].m_isClosedTo[ slot ] && !TFGameRules()->RoundHasBeenWon() )
				continue;

			m_cost[ link.m_place ] = cost;
			m_costStamp[ link.m_place ] = m_stamp;
			const Open_t there = { link.m_place, cost };
			open.Insert( there );
		}
	}
	return m_reached;
}


//---------------------------------------------------------------------------------------------
int CTFBotAreas::At( const Vector &pos, float maxDistance )
{
	if ( m_isMapped )
	{
		const int i = m_lists[ m_list ].AreaAt( pos, maxDistance );
		if ( i >= 0 )
			return m_ids[i];
	}
	return Nearest( pos, maxDistance );
}


//---------------------------------------------------------------------------------------------
int CTFBotAreas::Nearest( const Vector &pos, float maxDistance ) const
{
	int best = -1;
	float bestRange = Square( maxDistance );
	FOR_EACH_VEC( m_places, i )
	{
		if ( !m_places[i].m_isUsed )
			continue;

		const float range = m_places[i].ClosestTo( pos ).DistToSqr( pos );
		if ( range < bestRange )
		{
			bestRange = range;
			best = i;
		}
	}
	return best;
}


//---------------------------------------------------------------------------------------------
int CTFBotAreas::OfPlayer( CBasePlayer *player )
{
	const int i = player->entindex();
	if ( gpGlobals->curtime >= m_playerLook[i] || m_playerLook[i] > gpGlobals->curtime + 1.0f )
	{
		m_playerLook[i] = gpGlobals->curtime + 0.1f;
		const int place = At( player->GetAbsOrigin(), 96.0f );
		if ( place >= 0 )
		{
			m_playerPlace[i] = place;
		}
	}
	return ( m_playerPlace[i] >= 0 && m_places[ m_playerPlace[i] ].m_isUsed ) ? m_playerPlace[i] : -1;
}


//---------------------------------------------------------------------------------------------
int CTFBotAreas::OfSquare( int square, unsigned short serial ) const
{
	const int i = m_isMapped ? m_lists[ m_list ].AreaOf( square, serial ) : -1;
	return ( i >= 0 ) ? m_ids[i] : -1;
}


//---------------------------------------------------------------------------------------------
// spawn rooms and points shouldn't share places with what's around them
int CTFBotAreas::KindOf( const Vector &pos ) const
{
	const Vector middle = pos + Vector( 0, 0, HalfHumanHeight );
	FOR_EACH_VEC( m_zones, i )
	{
		const Zone_t &zone = m_zones[i];
		CBaseTrigger *trigger = static_cast< CBaseTrigger * >( zone.m_entity.Get() );
		if ( trigger && middle.x > zone.m_mins.x && middle.x < zone.m_maxs.x && middle.y > zone.m_mins.y && middle.y < zone.m_maxs.y && middle.z > zone.m_mins.z && middle.z < zone.m_maxs.z &&
			 ( trigger->PointIsWithin( middle ) || trigger->PointIsWithin( pos + Vector( 0, 0, 5 ) ) || trigger->PointIsWithin( pos + Vector( 0, 0, HumanHeight ) ) ) )
			return kZones + i;
	}
	FOR_EACH_VEC( m_rooms, i )
	{
		const Zone_t &room = m_rooms[i];
		CBaseTrigger *trigger = static_cast< CBaseTrigger * >( room.m_entity.Get() );
		if ( trigger && middle.x > room.m_mins.x && middle.x < room.m_maxs.x && middle.y > room.m_mins.y && middle.y < room.m_maxs.y && middle.z > room.m_mins.z && middle.z < room.m_maxs.z &&
			 trigger->PointIsWithin( middle ) )
			return i + 1;
	}
	return 0;
}


//---------------------------------------------------------------------------------------------
bool CTFBotAreas::IsClear( const Vector &from, const Vector &to ) const
{
	CTraceFilterSight filter;
	trace_t tr;
	UTIL_TraceLine( from, to, MASK_BLOCKLOS, &filter, &tr );
	return tr.fraction >= 1.0f;
}


//---------------------------------------------------------------------------------------------
// remembered once asked
int CTFBotAreas::Sees( int a, int b )
{
	if ( a == b )
		return SEES_MIDDLE;

	if ( a > b )
	{
		V_swap( a, b );
	}

	if ( m_seenSide < m_places.Count() && m_seenSide < kMostRemembered )
	{
		m_seenSide = MIN( AlignValue( m_places.Count() + 256, 256 ), kMostRemembered );
		m_seen.SetCount( m_seenSide * ( m_seenSide / 4 ) );
		V_memset( m_seen.Base(), 0, m_seen.Count() );
	}
	if ( b >= m_seenSide )
		return LookBetween( a, b );

	byte &cell = m_seen[ ( a * m_seenSide + b ) >> 2 ];
	const int shift = 2 * ( b & 3 );
	if ( !( ( cell >> shift ) & 3 ) )
	{
		cell |= LookBetween( a, b ) << shift;
	}
	return ( cell >> shift ) & 3;
}


//---------------------------------------------------------------------------------------------
int CTFBotAreas::LookBetween( int a, int b )
{
	const Vector eyes( 0, 0, kEyes );
	const Place_t *places[2] = { &m_places[a], &m_places[b] };
	if ( ( places[0]->m_center - places[1]->m_center ).IsLengthGreaterThan( kFarthestSight ) )
		return SEES_NOTHING;

	if ( m_pvsPlace != a && m_pvsPlace != b )
	{
		m_pvsPlace = a;
		engine->GetPVSForCluster( engine->GetClusterForOrigin( places[0]->m_center + eyes ), sizeof( m_pvs ), m_pvs );
	}
	const Place_t *other = places[ m_pvsPlace == a ? 1 : 0 ];
	Vector low, high;
	VectorMin( other->m_corner[0], other->m_corner[3], low );
	VectorMax( other->m_corner[0], other->m_corner[3], high );
	if ( !engine->CheckBoxInPVS( low + eyes, high + eyes, m_pvs, sizeof( m_pvs ) ) )
		return SEES_NOTHING;

	if ( IsClear( places[0]->m_center + eyes, places[1]->m_center + eyes ) )
		return SEES_MIDDLE;

	for ( int i = 0; i < 2; ++i )
	{
		// from the middle of one to the corners of the other
		const Place_t &to = *places[ 1 - i ];
		if ( to.m_corner[3].x - to.m_corner[0].x < kSmallPlace && to.m_corner[3].y - to.m_corner[0].y < kSmallPlace )
			continue;

		for ( int corner = 0; corner < 4; corner += 3 )
		{
			if ( IsClear( places[i]->m_center + eyes, 0.9f * to.m_corner[ corner ] + 0.1f * to.m_center + eyes ) )
				return SEES_SOME;
		}
	}
	return SEES_NOTHING;
}


//---------------------------------------------------------------------------------------------
const CUtlVector< int > &CTFBotAreas::Invasion( int home, int slot )
{
	const int asked = 2 * home + slot;
	if ( !m_places[ home ].m_isInvasionKnown[ slot ] && m_invasionAsked.Find( asked ) < 0 )
	{
		const int mostAsked = 48;
		if ( m_invasionAsked.Count() >= mostAsked )
		{
			m_invasionAsked.Remove( m_invasionTodo.Count() ? 1 : 0 );
		}
		m_invasionAsked.AddToTail( asked );
	}
	return m_places[ home ].m_invasion[ slot ];
}


//---------------------------------------------------------------------------------------------
// The first hidden places behind what can be seen from there, on the enemy's way in
void CTFBotAreas::WorkOutInvasion( double until )
{
	const int mostPlaces = 250;
	const int mostHidden = 2;			// looks past small things
	const float farthest = 2500.0f;
	const float behindTolerance = 100.0f;

	if ( !m_invasionAsked.Count() )
		return;

	if ( !m_invasionTodo.Count() )
	{
		// the one it's working on stays in front
		const int last = m_invasionAsked.Tail();
		m_invasionAsked.RemoveMultipleFromTail( 1 );
		m_invasionAsked.AddToHead( last );

		m_invasionNext = 0;
		m_invasionTodo.AddToTail( last / 2 );
		m_invasionMarks.SetCount( m_places.Count() );
		V_memset( m_invasionMarks.Base(), 0, m_invasionMarks.Count() );
		m_invasionMarks[ last / 2 ] = 1;
	}

	const int home = m_invasionAsked[0] / 2, slot = m_invasionAsked[0] & 1, enemy = 1 - slot;
	Place_t &from = m_places[ home ];
	while ( m_invasionNext < m_invasionTodo.Count() && m_invasionNext < mostPlaces && from.m_isUsed )
	{
		if ( Plat_FloatTime() > until )
			return;

		const int here = m_invasionTodo[ m_invasionNext++ ];
		const Place_t &place = m_places[ here ];
		for ( int i = 0; i < place.m_outs + place.m_ins; ++i )
		{
			const int next = ( i < place.m_outs ) ? m_out[ place.m_firstOut + i ].m_place : m_in[ place.m_firstIn + i - place.m_outs ].m_place;
			if ( m_invasionMarks[ next ] || ( m_places[ next ].m_center - from.m_center ).IsLengthGreaterThan( farthest ) )
				continue;

			const bool isHidden = ( Sees( home, next ) == SEES_NOTHING );
			m_invasionMarks[ next ] = isHidden ? m_invasionMarks[ here ] + 1 : 1;
			if ( isHidden && m_invasionMarks[ here ] == 1 && m_places[ next ].m_from[ enemy ] >= 0.0f && place.m_from[ enemy ] > m_places[ next ].m_from[ enemy ] &&
				 place.m_from[ enemy ] <= from.m_from[ enemy ] + behindTolerance )
			{
				from.m_invasion[ slot ].AddToTail( next );
			}
			if ( m_invasionMarks[ next ] <= mostHidden )
			{
				m_invasionTodo.AddToTail( next );
			}
		}
	}

	from.m_isInvasionKnown[ slot ] = true;
	m_invasionTodo.RemoveAll();
	m_invasionAsked.Remove( 0 );
}


//---------------------------------------------------------------------------------------------
void CTFBotAreas::CollectNextTo( int i, CUtlVector< int > *places ) const
{
	const Place_t &place = m_places[i];
	for ( int j = 0; j < place.m_outs; ++j )
	{
		places->AddToTail( m_out[ place.m_firstOut + j ].m_place );
	}
}


//---------------------------------------------------------------------------------------------
// a corner with walls on two sides
bool CTFBotAreas::FindHidingSpot( int i, Vector *spot ) const
{
	const Place_t &place = m_places[i];
	const Vector size = place.m_corner[3] - place.m_corner[0];
	const float insetX = MIN( 20.0f, 0.5f * size.x ), insetY = MIN( 20.0f, 0.5f * size.y );
	const int first = RandomInt( 0, 3 );
	for ( int n = 0; n < 4; ++n )
	{
		const int corner = ( first + n ) & 3;
		const float outX = ( corner & 1 ) ? 1.0f : -1.0f, outY = ( corner & 2 ) ? 1.0f : -1.0f;
		Vector pos = place.m_corner[ corner ] - Vector( outX * insetX, outY * insetY, 0 );
		pos.z = place.GetZ( pos.x, pos.y );

		const Vector eyes = pos + Vector( 0, 0, 40 );
		if ( !IsClear( eyes, eyes + Vector( outX * 56.0f, 0, 0 ) ) && !IsClear( eyes, eyes + Vector( 0, outY * 56.0f, 0 ) ) && IsClear( place.m_center + Vector( 0, 0, 40 ), eyes ) )
		{
			*spot = pos;
			return true;
		}
	}
	return false;
}


//---------------------------------------------------------------------------------------------
void CTFBotAreas::CollectPoint( int point, CUtlVector< int > *places, int *middle )
{
	*middle = -1;
	float best = FLT_MAX;
	FOR_EACH_VEC( m_zones, i )
	{
		CTriggerAreaCapture *trigger = static_cast< CTriggerAreaCapture * >( m_zones[i].m_entity.Get() );
		CTeamControlPoint *controlPoint = trigger ? trigger->GetControlPoint() : NULL;
		if ( !controlPoint || controlPoint->GetPointIndex() != point )
			continue;

		FOR_EACH_VEC( m_places, j )
		{
			if ( !m_places[j].m_isUsed || m_places[j].m_kind != kZones + i )
				continue;

			places->AddToTail( j );
			const float range = ( m_places[j].m_center - trigger->WorldSpaceCenter() ).Length2DSqr();
			if ( range < best )
			{
				best = range;
				*middle = j;
			}
		}
	}

	CTeamControlPointMaster *master = g_hControlPointMasters.Count() ? g_hControlPointMasters[0] : NULL;
	CTeamControlPoint *controlPoint = ( *middle < 0 && master ) ? master->GetControlPoint( point ) : NULL;
	if ( controlPoint )
	{
		*middle = At( controlPoint->GetAbsOrigin(), 300.0f );
		if ( *middle >= 0 )
		{
			places->AddToTail( *middle );
		}
	}
}


//---------------------------------------------------------------------------------------------
void CTFBotAreas::CollectExits( int slot, bool isOutside, CUtlVector< int > *places ) const
{
	const int room = slot ? TF_NAV_SPAWN_ROOM_BLUE : TF_NAV_SPAWN_ROOM_RED;
	const int notOutside = TF_NAV_SPAWN_ROOM_RED | TF_NAV_SPAWN_ROOM_BLUE;
	FOR_EACH_VEC( m_places, i )
	{
		const Place_t &place = m_places[i];
		if ( !place.m_isUsed || !( place.m_attributes & room ) || !( place.m_attributes & TF_NAV_SPAWN_ROOM_EXIT ) )
			continue;

		if ( !isOutside )
		{
			places->AddToTail( i );
			continue;
		}

		int largest = -1;
		float largestSize = 0.0f;
		for ( int j = 0; j < place.m_outs; ++j )
		{
			const int next = m_out[ place.m_firstOut + j ].m_place;
			const Vector size = m_places[ next ].m_corner[3] - m_places[ next ].m_corner[0];
			if ( !( m_places[ next ].m_attributes & notOutside ) && m_places[ next ].m_from[ 1 - slot ] >= 0.0f && size.x * size.y > largestSize )
			{
				largestSize = size.x * size.y;
				largest = next;
			}
		}
		if ( largest >= 0 && places->Find( largest ) < 0 )
		{
			places->AddToTail( largest );
		}
	}
}


//---------------------------------------------------------------------------------------------
void CTFBotAreas::OnCombat( const Vector &pos, int times )
{
	const int place = At( pos, 96.0f );
	if ( place < 0 )
		return;

	CUtlVector< int > from;
	from.AddToTail( place );
	const CUtlVector< int > &reached = Spread( from, tf_nav_in_combat_range.GetFloat(), StepHeight, StepHeight );
	FOR_EACH_VEC( reached, i )
	{
		Place_t &near = m_places[ reached[i] ];
		near.m_combat = MIN( 1.0f, near.m_combat + times * tf_nav_combat_build_rate.GetFloat() );
		near.m_combatTime = gpGlobals->curtime;
	}
}


//---------------------------------------------------------------------------------------------
// where Sentries can shoot
void CTFBotAreas::UpdateSentries( double until )
{
	bool isGone = false;
	FOR_EACH_VEC_BACK( m_sentries, i )
	{
		CBaseObject *object = m_sentries[i].m_object;
		if ( !object || object->IsDying() || object->IsCarried() || object->GetTeamNumber() != m_sentries[i].m_team || object->GetAbsOrigin().DistToSqr( m_sentries[i].m_pos ) > 16.0f )
		{
			m_sentries.FastRemove( i );
			isGone = true;
		}
	}
	if ( isGone )
	{
		FOR_EACH_VEC( m_places, i )
		{
			m_places[i].m_danger = 0;
		}
		FOR_EACH_VEC( m_sentries, i )
		{
			m_sentries[i].m_next = 0;
		}
	}

	for ( int i = 0; i < IBaseObjectAutoList::AutoList().Count(); ++i )
	{
		CBaseObject *object = static_cast< CBaseObject * >( IBaseObjectAutoList::AutoList()[i] );
		if ( object->GetType() != OBJ_SENTRYGUN || object->IsPlacing() || object->IsCarried() || object->IsDying() )
			continue;

		bool isKnown = false;
		FOR_EACH_VEC( m_sentries, j )
		{
			isKnown |= ( m_sentries[j].m_object.Get() == object );
		}
		if ( !isKnown )
		{
			Sentry_t sentry;
			sentry.m_object = object;
			sentry.m_pos = object->GetAbsOrigin();
			sentry.m_team = object->GetTeamNumber();
			sentry.m_next = 0;
			m_sentries.AddToTail( sentry );
		}
	}

	FOR_EACH_VEC( m_sentries, i )
	{
		Sentry_t &sentry = m_sentries[i];
		if ( sentry.m_next >= m_places.Count() )
			continue;

		const int here = At( sentry.m_pos, 96.0f );
		for ( ; here >= 0 && sentry.m_next < m_places.Count(); ++sentry.m_next )
		{
			Place_t &place = m_places[ sentry.m_next ];
			if ( !place.m_isUsed || place.ClosestTo( sentry.m_pos ).DistToSqr( sentry.m_pos ) > Square( SENTRY_MAX_RANGE ) )
				continue;
			if ( Plat_FloatTime() > until )
				return;
			if ( Sees( here, sentry.m_next ) != SEES_NOTHING )
			{
				place.m_danger |= ( sentry.m_team == TF_TEAM_RED ) ? TF_NAV_RED_SENTRY_DANGER : TF_NAV_BLUE_SENTRY_DANGER;
			}
		}
	}
}


//---------------------------------------------------------------------------------------------
void CTFBotAreas::StartTasting( CTFBot *bot )
{
	m_tasteSlot = bot ? TeamSlot( bot->GetTeamNumber() ) : -1;
	m_hasTasteCosts = false;
	m_teammates.RemoveAll();
	if ( m_tasteSlot < 0 || !m_listID )
		return;

	FOR_EACH_VEC( m_costEntities, i )
	{
		m_tasteCosts[i] = ( m_costEntities[i] && m_costEntities[i]->IsEnabled() ) ? MAX( 0.05f, m_costEntities[i]->GetCostMultiplier( bot ) ) : 1.0f;
		m_hasTasteCosts |= ( m_tasteCosts[i] != 1.0f );
	}

	// Spies shouldn't follow their team around
	for ( int i = 1; i <= gpGlobals->maxClients && bot->IsPlayerClass( TF_CLASS_SPY ); ++i )
	{
		CBasePlayer *player = UTIL_PlayerByIndex( i );
		if ( player && player != bot && player->IsAlive() && player->InSameTeam( bot ) )
		{
			m_teammates.AddToTail( OfPlayer( player ) );
		}
	}
}


//---------------------------------------------------------------------------------------------
float CTFBotAreas::TasteOf( int routeType, int square, unsigned short serial ) const
{
	const int i = ( m_tasteSlot >= 0 ) ? OfSquare( square, serial ) : -1;
	if ( i < 0 )
		return 1.0f;

	const Place_t &place = m_places[i];
	if ( place.m_isNavBlockedTo[ m_tasteSlot ] )
		return -1.0f;

	float taste = 1.0f;
	const bool isDangerous = ( place.m_danger & ( m_tasteSlot ? TF_NAV_RED_SENTRY_DANGER : TF_NAV_BLUE_SENTRY_DANGER ) ) != 0;
	if ( routeType == SAFEST_ROUTE )
	{
		if ( place.m_combat > 0.0f )
		{
			taste += 3.0f * MAX( 0.0f, place.m_combat - ( gpGlobals->curtime - place.m_combatTime ) * tf_nav_combat_decay_rate.GetFloat() );
		}
		if ( isDangerous )
		{
			taste *= 5.0f;
		}
	}
	else if ( routeType == DEFAULT_ROUTE && isDangerous )
	{
		taste *= 2.0f;
	}

	int teammates = 0;
	FOR_EACH_VEC( m_teammates, j )
	{
		teammates += ( m_teammates[j] == i ) ? 1 : 0;
	}
	taste += MIN( 2.0f * teammates, 6.0f );

	for ( int j = 0; m_hasTasteCosts && ( place.m_costs >> j ); ++j )
	{
		if ( place.m_costs & ( 1 << j ) )
		{
			taste *= m_tasteCosts[j];
		}
	}
	return taste;
}


//---------------------------------------------------------------------------------------------
int TFBotAreas_KindOf( const Vector &pos )
{
	return s_Areas.KindOf( pos );
}

void TFBotAreas_StartTasting( CTFBot *bot )
{
	s_Areas.StartTasting( bot );
}

float TFBotAreas_TasteOf( int routeType, int square, unsigned short serial )
{
	return s_Areas.TasteOf( routeType, square, serial );
}

void TFBotAreas_OnCombat( const Vector &pos, int times )
{
	if ( s_Areas.IsReady() )
	{
		s_Areas.OnCombat( pos, times );
	}
}

bool TFBotAreas_IsMeshDone( void )
{
	return s_Areas.IsMapped();
}

int TFBotAreas_ListID( void )
{
	if ( tf_bot_use_dynamesh.GetBool() && Dynamesh_IsActive() )
		return s_Areas.ListID();
	return -TheNavAreas.Count();
}

int TFBotAreas_Count( void )
{
	if ( tf_bot_use_dynamesh.GetBool() && Dynamesh_IsActive() )
		return s_Areas.IsReady() ? s_Areas.Count() : 0;
	return TheNavAreas.Count();
}

CTFBotArea TFBotAreas_Get( int i )
{
	if ( tf_bot_use_dynamesh.GetBool() && Dynamesh_IsActive() )
		return CTFBotArea::FromPlace( i );
	return static_cast< CTFNavArea * >( TheNavAreas[i] );
}


//---------------------------------------------------------------------------------------------
CTFBotArea TFBotAreas_PickVisible( CUtlVector< CTFBotArea > *areas, const CTFBotArea &from )
{
	const int mostTries = 40;
	for ( int i = 0; i < mostTries && areas->Count(); ++i )
	{
		const int which = RandomInt( 0, areas->Count()-1 );
		const CTFBotArea area = areas->Element( which );
		if ( area->IsPotentiallyVisible( from ) )
			return area;

		areas->FastRemove( which );
	}
	return NULL;
}


//---------------------------------------------------------------------------------------------
CTFBotArea CTFBotArea::FromPlace( int place )
{
	CTFBotArea area;
	if ( place >= 0 && place < s_Areas.Count() && s_Areas.Get( place ).m_isUsed )
	{
		area.m_place = place;
		area.m_serial = s_Areas.Get( place ).m_serial;
		area.m_center = s_Areas.Get( place ).m_center;
	}
	return area;
}


//---------------------------------------------------------------------------------------------
int CTFBotArea::Place( void ) const
{
	if ( m_place >= 0 && !s_Areas.IsPlace( m_place, m_serial ) )
	{
		// it's cut up differently now
		m_place = s_Areas.Nearest( m_center, 64.0f );
		m_serial = ( m_place >= 0 ) ? s_Areas.Get( m_place ).m_serial : 0;
	}
	return m_place;
}


//---------------------------------------------------------------------------------------------
bool CTFBotArea::operator==( const CTFBotArea &other ) const
{
	const int mine = Place(), theirs = other.Place();
	if ( mine >= 0 && theirs >= 0 )
		return mine == theirs;
	if ( mine < 0 && theirs < 0 )
		return m_navArea == other.m_navArea;

	// picked from one, standing on the other
	const CTFBotArea &onMesh = ( mine >= 0 ) ? *this : other, &onNav = ( mine >= 0 ) ? other : *this;
	return onNav.m_navArea && onMesh.Contains( onNav.m_navArea->GetCenter() );
}


//---------------------------------------------------------------------------------------------
CTFNavArea *CTFBotArea::FindNavArea( void ) const
{
	return ( Place() >= 0 ) ? static_cast< CTFNavArea * >( TheNavMesh->GetNearestNavArea( GetCenter() ) ) : m_navArea;
}

int CTFBotArea::GetID( void ) const
{
	const int place = Place();
	return ( place >= 0 ) ? place + 1 : m_navArea ? m_navArea->GetID() : 0;
}

Vector CTFBotArea::GetCenter( void ) const
{
	const int place = Place();
	return ( place >= 0 ) ? s_Areas.Get( place ).m_center : m_navArea ? m_navArea->GetCenter() : m_center;
}

float CTFBotArea::GetSizeX( void ) const
{
	const int place = Place();
	return ( place >= 0 ) ? s_Areas.Get( place ).m_corner[3].x - s_Areas.Get( place ).m_corner[0].x : m_navArea ? m_navArea->GetSizeX() : 0.0f;
}

float CTFBotArea::GetSizeY( void ) const
{
	const int place = Place();
	return ( place >= 0 ) ? s_Areas.Get( place ).m_corner[3].y - s_Areas.Get( place ).m_corner[0].y : m_navArea ? m_navArea->GetSizeY() : 0.0f;
}


//---------------------------------------------------------------------------------------------
Vector CTFBotArea::GetRandomPoint( void ) const
{
	const int place = Place();
	if ( place < 0 )
		return m_navArea ? m_navArea->GetRandomPoint() : m_center;

	const Place_t &here = s_Areas.Get( place );
	const float edge = 12.0f;
	Vector pos;
	pos.x = RandomFloat( here.m_corner[0].x + edge, here.m_corner[3].x - edge );
	pos.y = RandomFloat( here.m_corner[0].y + edge, here.m_corner[3].y - edge );
	pos.z = here.GetZ( pos.x, pos.y );
	return pos;
}


//---------------------------------------------------------------------------------------------
void CTFBotArea::GetClosestPointOnArea( const Vector &pos, Vector *close ) const
{
	const int place = Place();
	if ( place >= 0 )
	{
		*close = s_Areas.Get( place ).ClosestTo( pos );
	}
	else if ( m_navArea )
	{
		m_navArea->GetClosestPointOnArea( pos, close );
	}
	else
	{
		*close = pos;
	}
}

bool CTFBotArea::Contains( const Vector &pos ) const
{
	const int place = Place();
	return ( place >= 0 ) ? s_Areas.At( pos, 64.0f ) == place : m_navArea && m_navArea->Contains( pos );
}


//---------------------------------------------------------------------------------------------
bool CTFBotArea::FindHidingSpot( Vector *spot ) const
{
	const int place = Place();
	if ( place >= 0 )
		return s_Areas.FindHidingSpot( place, spot );

	if ( !m_navArea || !m_navArea->GetHidingSpots()->Count() )
		return false;
	*spot = m_navArea->GetHidingSpots()->Element( RandomInt( 0, m_navArea->GetHidingSpots()->Count()-1 ) )->GetPosition();
	return true;
}


//---------------------------------------------------------------------------------------------
void CTFBotArea::CollectAdjacentAreas( CUtlVector< CTFBotArea > *areas ) const
{
	const int place = Place();
	if ( place >= 0 )
	{
		CUtlVector< int > places;
		s_Areas.CollectNextTo( place, &places );
		FOR_EACH_VEC( places, i )
		{
			areas->AddToTail( FromPlace( places[i] ) );
		}
		return;
	}

	for ( int dir = 0; dir < NUM_DIRECTIONS && m_navArea; ++dir )
	{
		const NavConnectVector *adjacent = m_navArea->GetAdjacentAreas( (NavDirType)dir );
		FOR_EACH_VEC( *adjacent, i )
		{
			areas->AddToTail( static_cast< CTFNavArea * >( adjacent->Element( i ).area ) );
		}
	}
}


//---------------------------------------------------------------------------------------------
bool CTFBotArea::HasAttributeTF( int flags ) const
{
	const int place = Place();
	return ( place >= 0 ) ? ( ( s_Areas.Get( place ).m_attributes | s_Areas.Get( place ).m_danger ) & flags ) != 0 : m_navArea && m_navArea->HasAttributeTF( flags );
}

bool CTFBotArea::IsBlocked( int team ) const
{
	const int place = Place();
	const int slot = TeamSlot( team );
	return ( place >= 0 ) ? slot >= 0 && s_Areas.Get( place ).m_isClosedTo[ slot ] : m_navArea && m_navArea->IsBlocked( team );
}

bool CTFBotArea::IsHarsh( void ) const
{
	const int place = Place();
	return place >= 0 && s_Areas.Get( place ).m_isHarsh;
}

float CTFBotArea::GetIncursionDistance( int team ) const
{
	const int place = Place();
	const int slot = TeamSlot( team );
	return ( place >= 0 ) ? ( slot >= 0 ? s_Areas.Get( place ).m_from[ slot ] : -1.0f ) : m_navArea ? m_navArea->GetIncursionDistance( team ) : -1.0f;
}


//---------------------------------------------------------------------------------------------
void CTFBotArea::CollectEnemyInvasionAreas( int myTeam, CUtlVector< CTFBotArea > *areas ) const
{
	const int place = Place();
	const int slot = TeamSlot( myTeam );
	if ( place >= 0 && slot >= 0 )
	{
		const CUtlVector< int > &invasion = s_Areas.Invasion( place, slot );
		FOR_EACH_VEC( invasion, i )
		{
			areas->AddToTail( FromPlace( invasion[i] ) );
		}
	}
	else if ( m_navArea )
	{
		const CUtlVector< CTFNavArea * > &invasion = m_navArea->GetEnemyInvasionAreaVector( myTeam );
		FOR_EACH_VEC( invasion, i )
		{
			areas->AddToTail( invasion[i] );
		}
	}
}


//---------------------------------------------------------------------------------------------
bool CTFBotArea::IsPotentiallyVisible( const CTFBotArea &other ) const
{
	const int place = Place(), otherPlace = other.Place();
	if ( place >= 0 && otherPlace >= 0 )
		return s_Areas.Sees( place, otherPlace ) != CTFBotAreas::SEES_NOTHING;
	return m_navArea && other.m_navArea && m_navArea->IsPotentiallyVisible( other.m_navArea );
}

bool CTFBotArea::IsCompletelyVisible( const CTFBotArea &other ) const
{
	const int place = Place(), otherPlace = other.Place();
	if ( place >= 0 && otherPlace >= 0 )
		return s_Areas.Sees( place, otherPlace ) == CTFBotAreas::SEES_MIDDLE;
	return m_navArea && other.m_navArea && m_navArea->IsCompletelyVisible( other.m_navArea );
}

bool CTFBotArea::IsPotentiallyVisibleToTeam( int team ) const
{
	const int place = Place();
	if ( place < 0 )
		return m_navArea && m_navArea->IsPotentiallyVisibleToTeam( team );

	for ( int i = 1; i <= gpGlobals->maxClients; ++i )
	{
		CBasePlayer *player = UTIL_PlayerByIndex( i );
		const int playerPlace = ( player && player->IsAlive() && player->GetTeamNumber() == team ) ? s_Areas.OfPlayer( player ) : -1;
		if ( playerPlace >= 0 && s_Areas.Sees( place, playerPlace ) != CTFBotAreas::SEES_NOTHING )
			return true;
	}
	return false;
}


//---------------------------------------------------------------------------------------------
class CCollectVisibleNavAreas
{
public:
	CCollectVisibleNavAreas( const Vector &from, float range, CUtlVector< CTFBotArea > *areas ) : m_from( from ), m_range( range ), m_areas( areas ) {}

	bool operator() ( CNavArea *area )
	{
		if ( ( area->GetCenter() - m_from ).IsLengthLessThan( m_range ) )
		{
			m_areas->AddToTail( static_cast< CTFNavArea * >( area ) );
		}
		return true;
	}

	Vector m_from;
	float m_range;
	CUtlVector< CTFBotArea > *m_areas;
};

void CTFBotArea::CollectVisibleAreas( float range, CUtlVector< CTFBotArea > *areas ) const
{
	const int place = Place();
	if ( place >= 0 )
	{
		const Vector center = s_Areas.Get( place ).m_center;
		for ( int i = 0; i < s_Areas.Count(); ++i )
		{
			if ( s_Areas.Get( i ).m_isUsed && ( s_Areas.Get( i ).m_center - center ).IsLengthLessThan( range ) && s_Areas.Sees( place, i ) != CTFBotAreas::SEES_NOTHING )
			{
				areas->AddToTail( FromPlace( i ) );
			}
		}
	}
	else if ( m_navArea )
	{
		CCollectVisibleNavAreas collect( m_navArea->GetCenter(), range, areas );
		m_navArea->ForAllPotentiallyVisibleAreas( collect );
	}
}


//---------------------------------------------------------------------------------------------
float CTFBotArea::GetCombatIntensity( void ) const
{
	const int place = Place();
	if ( place < 0 )
		return m_navArea ? m_navArea->GetCombatIntensity() : 0.0f;

	const Place_t &here = s_Areas.Get( place );
	return MAX( 0.0f, here.m_combat - ( gpGlobals->curtime - here.m_combatTime ) * tf_nav_combat_decay_rate.GetFloat() );
}


//---------------------------------------------------------------------------------------------
bool CTFBot::UsesMeshAreas( void ) const
{
	return UsesDynamesh() && s_Areas.IsReady();
}

CTFBotArea CTFBot::GetAreaAt( const Vector &pos, float maxDistance ) const
{
	if ( UsesMeshAreas() )
		return CTFBotArea::FromPlace( s_Areas.At( pos, maxDistance ) );
	return static_cast< CTFNavArea * >( TheNavMesh->GetNearestNavArea( pos, false, maxDistance ) );
}

CTFBotArea CTFBot::GetAreaOf( CBaseEntity *who ) const
{
	if ( !who )
		return NULL;

	CBaseCombatCharacter *character = who->MyCombatCharacterPointer();
	if ( UsesMeshAreas() )
		return CTFBotArea::FromPlace( who->IsPlayer() ? s_Areas.OfPlayer( static_cast< CBasePlayer * >( who ) ) : s_Areas.At( who->GetAbsOrigin(), 200.0f ) );
	if ( character )
	{
		if ( !character->IsPlayer() )
		{
			character->UpdateLastKnownArea();
		}
		return static_cast< CTFNavArea * >( character->GetLastKnownArea() );
	}
	return static_cast< CTFNavArea * >( TheNavMesh->GetNearestNavArea( who ) );
}

bool CTFBot::IsAtArea( const CTFBotArea &area ) const
{
	const float closeEnough = 40.0f;
	return area && ( GetArea() == area || IsRangeLessThan( area->GetCenter(), closeEnough ) );
}

CTFBotArea CTFBot::GetArea( void ) const
{
	return GetAreaOf( const_cast< CTFBot * >( this ) );
}

int CTFBot::GetAreaCount( void ) const
{
	return UsesMeshAreas() ? s_Areas.Count() : TheNavAreas.Count();
}

CTFBotArea CTFBot::GetAreaByIndex( int i ) const
{
	return UsesMeshAreas() ? CTFBotArea::FromPlace( i ) : CTFBotArea( static_cast< CTFNavArea * >( TheNavAreas[i] ) );
}


//---------------------------------------------------------------------------------------------
CTFBotArea CTFBot::GetPointArea( const CTeamControlPoint *point ) const
{
	if ( !point )
		return NULL;
	if ( !UsesMeshAreas() )
		return TheTFNavMesh()->GetControlPointCenterArea( const_cast< CTeamControlPoint * >( point )->GetPointIndex() );

	CUtlVector< int > places;
	int middle;
	s_Areas.CollectPoint( const_cast< CTeamControlPoint * >( point )->GetPointIndex(), &places, &middle );
	return CTFBotArea::FromPlace( middle );
}

void CTFBot::CollectPointAreas( const CTeamControlPoint *point, CUtlVector< CTFBotArea > *areas ) const
{
	if ( !point )
		return;

	const int index = const_cast< CTeamControlPoint * >( point )->GetPointIndex();
	if ( UsesMeshAreas() )
	{
		CUtlVector< int > places;
		int middle;
		s_Areas.CollectPoint( index, &places, &middle );
		FOR_EACH_VEC( places, i )
		{
			areas->AddToTail( CTFBotArea::FromPlace( places[i] ) );
		}
		return;
	}

	const CUtlVector< CTFNavArea * > *navAreas = TheTFNavMesh()->GetControlPointAreas( index );
	for ( int i = 0; navAreas && i < navAreas->Count(); ++i )
	{
		areas->AddToTail( navAreas->Element( i ) );
	}
}


//---------------------------------------------------------------------------------------------
void CTFBot::CollectSpawnExits( int team, bool isOutside, CUtlVector< CTFBotArea > *areas ) const
{
	if ( UsesMeshAreas() )
	{
		CUtlVector< int > places;
		if ( TeamSlot( team ) >= 0 )
		{
			s_Areas.CollectExits( TeamSlot( team ), isOutside, &places );
		}
		FOR_EACH_VEC( places, i )
		{
			areas->AddToTail( CTFBotArea::FromPlace( places[i] ) );
		}
		return;
	}

	CUtlVector< CTFNavArea * > navAreas;
	if ( isOutside )
	{
		TheTFNavMesh()->CollectSpawnRoomThresholdAreas( &navAreas, team );
	}
	else if ( TheTFNavMesh()->GetSpawnRoomExitAreas( team ) )
	{
		navAreas.AddVectorToTail( *TheTFNavMesh()->GetSpawnRoomExitAreas( team ) );
	}
	FOR_EACH_VEC( navAreas, i )
	{
		areas->AddToTail( navAreas[i] );
	}
}


//---------------------------------------------------------------------------------------------
class CCollectNavAreasAround : public ISearchSurroundingAreasFunctor
{
public:
	CCollectNavAreasAround( const CTFBot *me, CUtlVector< CTFBotAreaNearby > *areas, float maxUp, float maxDown ) : m_me( me ), m_areas( areas ), m_maxUp( maxUp ), m_maxDown( maxDown )
	{
		m_isLeavingClosedRoom = me->IsInClosedSpawnRoom( me->GetLastKnownArea() );
	}

	virtual bool operator() ( CNavArea *area, CNavArea *priorArea, float travelDistanceSoFar )
	{
		CTFBotAreaNearby nearby = { static_cast< CTFNavArea * >( area ), travelDistanceSoFar };
		m_areas->AddToTail( nearby );
		return true;
	}

	virtual bool ShouldSearch( CNavArea *adjArea, CNavArea *currentArea, float travelDistanceSoFar )
	{
		const float up = currentArea->ComputeAdjacentConnectionHeightChange( adjArea );
		return up <= m_maxUp && up >= -m_maxDown && !adjArea->IsBlocked( m_me->GetTeamNumber() ) && ( m_isLeavingClosedRoom || !m_me->IsInClosedSpawnRoom( adjArea ) );
	}

	const CTFBot *m_me;
	CUtlVector< CTFBotAreaNearby > *m_areas;
	float m_maxUp;
	float m_maxDown;
	bool m_isLeavingClosedRoom;
};

void CTFBot::CollectAreasAround( const CTFBotArea &start, float maxTravel, float maxUp, float maxDown, CUtlVector< CTFBotAreaNearby > *areas ) const
{
	if ( !UsesMeshAreas() )
	{
		if ( start.GetNavArea() )
		{
			CCollectNavAreasAround collect( this, areas, maxUp, maxDown );
			SearchSurroundingAreas( start.GetNavArea(), collect, maxTravel );
		}
		return;
	}

	CUtlVector< int > from;
	from.AddToTail( start.Place() >= 0 ? start.Place() : start ? s_Areas.At( start.GetCenter(), 200.0f ) : -1 );
	if ( from[0] < 0 )
		return;

	const int slot = GetArea().IsBlocked( GetTeamNumber() ) ? -1 : TeamSlot( GetTeamNumber() );
	const CUtlVector< int > &reached = s_Areas.Spread( from, maxTravel, maxUp, maxDown, slot );
	areas->EnsureCapacity( reached.Count() );
	FOR_EACH_VEC( reached, i )
	{
		CTFBotAreaNearby nearby = { CTFBotArea::FromPlace( reached[i] ), s_Areas.TravelTo( reached[i] ) };
		areas->AddToTail( nearby );
	}
}


//---------------------------------------------------------------------------------------------
float CTFBot::GetTravelDistance( const CTFBotArea &from, const CTFBotArea &to, float maxTravel )
{
	if ( !UsesMeshAreas() )
	{
		CTFBotPathCost cost( this, FASTEST_ROUTE );
		return ( from.GetNavArea() && to.GetNavArea() ) ? NavAreaTravelDistance( from.GetNavArea(), to.GetNavArea(), cost, maxTravel ) : -1.0f;
	}

	CUtlVector< int > places;
	places.AddToTail( from.Place() );
	if ( places[0] < 0 || to.Place() < 0 )
		return -1.0f;

	const int slot = GetArea().IsBlocked( GetTeamNumber() ) ? -1 : TeamSlot( GetTeamNumber() );
	s_Areas.Spread( places, maxTravel > 0.0f ? maxTravel : FLT_MAX, FLT_MAX, FLT_MAX, slot, to.Place() );
	return s_Areas.TravelTo( to.Place() );
}


//---------------------------------------------------------------------------------------------
void CTFBot::GetTravelDistances( const CTFBotArea &from, const CUtlVector< CTFBotArea > &to, float maxTravel, float maxUp, float maxDown, CUtlVector< float > *distances ) const
{
	distances->SetCount( to.Count() );
	if ( !to.Count() )
		return;

	CUtlVector< CTFBotAreaNearby > nearby;
	CollectAreasAround( from, maxTravel, maxUp, maxDown, &nearby );
	FOR_EACH_VEC( to, i )
	{
		float &distance = distances->Element( i );
		distance = -1.0f;
		if ( to[i].Place() >= 0 && nearby.Count() )
		{
			distance = s_Areas.TravelTo( to[i].Place() );
		}
		for ( int j = 0; j < nearby.Count() && to[i].GetNavArea(); ++j )
		{
			if ( nearby[j].m_area.GetNavArea() == to[i].GetNavArea() )
			{
				distance = nearby[j].m_travel;
				break;
			}
		}
	}
}


//---------------------------------------------------------------------------------------------
bool CTFBot::IsAreaUsable( const CTFBotArea &area ) const
{
	if ( area.Place() >= 0 )
		return !area->IsHarsh() && !area->IsBlocked( GetTeamNumber() );
	return area.GetNavArea() && m_locomotor->IsAreaTraversable( area.GetNavArea() );
}

bool CTFBot::IsInClosedSpawnRoom( const CTFBotArea &area ) const
{
	if ( area.Place() >= 0 )
		return area.IsBlocked( GetTeamNumber() );
	return IsInClosedSpawnRoom( static_cast< const CNavArea * >( area.GetNavArea() ) );
}
