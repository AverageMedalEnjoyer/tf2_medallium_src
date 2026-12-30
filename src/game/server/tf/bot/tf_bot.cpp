//========= Copyright Valve Corporation, All rights reserved. ============//
// tf_bot.cpp
// Team Fortress NextBot
// Michael Booth, February 2009

#include "cbase.h"
#include "tf_player.h"
#include "tf_gamerules.h"
#include "tf_obj_sentrygun.h"
#include "team_control_point_master.h"
#include "tf_weapon_pipebomblauncher.h"
#include "team_train_watcher.h"
#include "tf_bot.h"
#include "tf_bot_manager.h"
#include "tf_bot_vision.h"
#include "tf_team.h"
#include "bot/map_entities/tf_bot_generator.h"
#include "trigger_area_capture.h"
#include "GameEventListener.h"
#include "NextBotUtil.h"
#include "tier3/tier3.h"
#include "vgui/ILocalize.h"
#include "econ_item_system.h"
#include "bot/behavior/tf_bot_use_item.h"
#include "tf_wearable_weapons.h"
#include "tf_weapon_buff_item.h"
#include "tf_weapon_lunchbox.h"
#include "tf_weapon_medigun.h"
#include "tf_weapon_pipebomblauncher.h"
#include "func_respawnroom.h"
#include "soundenvelope.h"

#include "bot/behavior/demoman/tf_bot_prepare_stickybomb_trap.h"
#include "bot/behavior/demoman/tf_bot_stickybomb_sentrygun.h"

#include "econ_entity_creation.h"

#include "player_vs_environment/tf_population_manager.h"

#include "bot/behavior/tf_bot_behavior.h"
#include "bot/behavior/engineer/tf_bot_engineer_building.h"
#include "bot/map_entities/tf_bot_generator.h"
#include "bot/map_entities/tf_bot_hint_entity.h"

ConVar tf_bot_force_class( "tf_bot_force_class", "", FCVAR_GAMEDLL, "If set to a class name, all TFBots will respawn as that class" );

ConVar tf_bot_notice_gunfire_range( "tf_bot_notice_gunfire_range", "3000", FCVAR_GAMEDLL );
ConVar tf_bot_notice_quiet_gunfire_range( "tf_bot_notice_quiet_gunfire_range", "500", FCVAR_GAMEDLL );
ConVar tf_bot_sniper_personal_space_range( "tf_bot_sniper_personal_space_range", "1000", FCVAR_CHEAT, "Enemies beyond this range don't worry the Sniper" );
ConVar tf_bot_pyro_deflect_tolerance( "tf_bot_pyro_deflect_tolerance", "0.5", FCVAR_CHEAT );
ConVar tf_bot_keep_class_after_death( "tf_bot_keep_class_after_death", "0", FCVAR_GAMEDLL );
ConVar tf_bot_prefix_name_with_difficulty( "tf_bot_prefix_name_with_difficulty", "0", FCVAR_GAMEDLL, "Append the skill level of the bot to the bot's name" );
ConVar tf_bot_near_point_travel_distance( "tf_bot_near_point_travel_distance", "750", FCVAR_CHEAT, "If within this travel distance to the current point, bot is 'near' it" );
ConVar tf_bot_pyro_shove_away_range( "tf_bot_pyro_shove_away_range", "250", FCVAR_CHEAT, "If a Pyro bot's target is closer than this, compression blast them away" );
ConVar tf_bot_pyro_always_reflect( "tf_bot_pyro_always_reflect", "0", FCVAR_CHEAT, "Pyro bots will always reflect projectiles fired at them. For tesing/debugging purposes." );

ConVar tf_bot_sniper_spot_min_range( "tf_bot_sniper_spot_min_range", "1000", FCVAR_CHEAT );
ConVar tf_bot_sniper_spot_max_count( "tf_bot_sniper_spot_max_count", "10", FCVAR_CHEAT, "Stop searching for sniper spots when each side has found this many" );
ConVar tf_bot_sniper_spot_search_count( "tf_bot_sniper_spot_search_count", "10", FCVAR_CHEAT, "Search this many times per behavior update frame" );
ConVar tf_bot_sniper_spot_point_tolerance( "tf_bot_sniper_spot_point_tolerance", "750", FCVAR_CHEAT );
ConVar tf_bot_sniper_spot_epsilon( "tf_bot_sniper_spot_epsilon", "100", FCVAR_CHEAT );

ConVar tf_bot_sniper_goal_entity_move_tolerance( "tf_bot_sniper_goal_entity_move_tolerance", "500", FCVAR_CHEAT );

ConVar tf_bot_suspect_spy_touch_interval( "tf_bot_suspect_spy_touch_interval", "5", FCVAR_CHEAT, "How many seconds back to look for touches against suspicious spies" );
ConVar tf_bot_suspect_spy_forget_cooldown( "tf_bot_suspect_spy_forget_cooldown", "5", FCVAR_CHEAT, "How long to consider a suspicious spy as suspicious" );

ConVar tf_bot_debug_tags( "tf_bot_debug_tags", "0", FCVAR_CHEAT, "ent_text will only show tags on bots" );

ConVar tf_bot_spawn_use_preset_roster( "tf_bot_spawn_use_preset_roster", "1", FCVAR_CHEAT, "Bot will choose class from a preset class table." );

ConVar tf_bot_give_items( "tf_bot_give_items", "1", FCVAR_GAMEDLL, "If nonzero, bots spawn with a random loadout." );
ConVar tf_bot_give_items_nosteamcheck( "tf_bot_give_items_nosteamcheck", "1", FCVAR_GAMEDLL, "If nonzero, bots get loadouts even when no Steam client is logged in (needed on dedicated servers)." );
ConVar tf_bot_give_items_nocosmetics( "tf_bot_give_items_nocosmetics", "0", FCVAR_GAMEDLL, "If nonzero, bots wear no random cosmetics. Set to 0 to give each bot a hat, a misc item and a third cosmetic (see tf_bot_give_items_medals)." );
ConVar tf_bot_give_items_medals( "tf_bot_give_items_medals", "1", FCVAR_GAMEDLL, "If nonzero, a bot's third cosmetic is a tournament medal. If 0, it is another regular misc item instead." );
ConVar tf_bot_give_items_skip_australiums( "tf_bot_give_items_skip_australiums", "0", FCVAR_GAMEDLL, "If nonzero, bots never roll Australium weapons." );
ConVar tf_bot_give_items_australium_rarity( "tf_bot_give_items_australium_rarity", "3", FCVAR_GAMEDLL, "Australium rarity: roughly 1 in N (higher = rarer)." );
ConVar tf_bot_give_items_killstreak( "tf_bot_give_items_killstreak", "1", FCVAR_GAMEDLL, "If nonzero, bots can roll Killstreak weapons." );
ConVar tf_bot_give_items_killstreak_rarity( "tf_bot_give_items_killstreak_rarity", "6", FCVAR_GAMEDLL, "Killstreak rarity: roughly 1 in N (higher = rarer)." );
ConVar tf_bot_give_items_killstreak_professional_rarity( "tf_bot_give_items_killstreak_professional_rarity", "4", FCVAR_GAMEDLL, "Higher = rarer Professional / Specialized Killstreaks." );

// Bot Chat Commands
ConVar tf_bot_chat_allow( "tf_bot_chat_allow", "1", FCVAR_REPLICATED | FCVAR_NOTIFY, "When set to 1, bots will send things in chat depending on the context." );
ConVar tf_bot_chat_allow_mvmrobots("tf_bot_chat_allow_mvmrobots", "0", FCVAR_REPLICATED | FCVAR_NOTIFY, "When set to 1, robots in MVM will use chat.");
ConVar tf_bot_chat_chance( "tf_bot_chat_chance", "0.30", FCVAR_REPLICATED, "The percent of chance that a bot will send a chat message (0.30 = 30%). Cannot go below 0.05 (5%) and cannot go above 1.0 (100%.)" );
ConVar tf_bot_chat_chance_bybotcount( "tf_bot_chat_chance_bybotcount", "1", FCVAR_REPLICATED, "When set to 1, the chance a bot can send a chat message scales down the more bots there are in a map (does not count MVM robots)." );
ConVar tf_bot_chat_chance_bybotcount_percentage( "tf_bot_chat_chance_bybotcount_percentage", "0.01", FCVAR_REPLICATED, "The amount each bot scales the chance of sending a chat message down (0.01 = 1%)." );
ConVar tf_bot_chat_allow_typo( "tf_bot_chat_allow_typo", "0", FCVAR_REPLICATED | FCVAR_NOTIFY, "When set to 1, bots have a 50% chance to make typos in chat messages by randomly removing 1-3 characters." );

ConVar tf_bot_debug_blastjump_spots( "tf_bot_debug_blastjump_spots", "0", FCVAR_CHEAT, "Draw all generated blast jump spots and their valid arc directions" );
ConVar tf_bot_blastjump_gen_per_frame( "tf_bot_blastjump_gen_per_frame", "10", FCVAR_CHEAT, "How many nav areas to test per frame while generating" );

ConVar tf_bot_engineer_use_build_spots( "tf_bot_engineer_use_build_spots", "1", FCVAR_CHEAT, "If set, Engineer bots pick where to put their Sentry from the generated engineer build spots" );
ConVar tf_bot_debug_engineer_build_spots( "tf_bot_debug_engineer_build_spots", "0", FCVAR_CHEAT, "Draw all generated engineer build spots" );

extern ConVar tf_bot_sniper_spot_max_count;
extern ConVar tf_bot_fire_weapon_min_time;
extern ConVar tf_bot_sniper_misfire_chance;
extern ConVar tf_bot_difficulty;
extern ConVar tf_bot_farthest_visible_theater_sample_count;
extern ConVar tf_bot_sniper_spot_min_range;
extern ConVar tf_bot_sniper_spot_epsilon;
extern ConVar tf_mvm_miniboss_min_health;
extern ConVar tf_bot_path_lookahead_range;

extern ConVar tf_mvm_miniboss_scale;

static const float kMinSpotSeparation	= 120.0f;
static const float kUpClearance		= 500.0f;
static const float kArcClearance	= 500.0f;
static const float kArcHeight		= 180.0f;
static const int   kArcSegments		= 8;
static const float kSideClearance	= 30.0f;

CUtlVector< BlastJumpSpot_t >	g_BlastJumpSpots;
bool							g_bBlastJumpSpotsReady = false;

// ----------------------------------------------------------------------
static bool IsTooCloseToExistingBlastJumpSpot( const Vector &pos )
{
	for ( int i = 0; i < g_BlastJumpSpots.Count(); ++i )
	{
		if ( ( pos - g_BlastJumpSpots[i].m_origin ).IsLengthLessThan( kMinSpotSeparation ) )
			return true;
	}
	return false;
}

// ----------------------------------------------------------------------
static bool BlastJumpTraceArcClear( const Vector &start, const Vector &dir, float sideClearance )
{
	Vector cur = start + Vector( 0, 0, 8.0f );
	const float stepLen = kArcClearance / kArcSegments;
	const Vector side = sideClearance * Vector( -dir.y, dir.x, 0.0f );

	for ( int i = 1; i <= kArcSegments; ++i )
	{
		float t = (float)i / (float)kArcSegments;
		float height = 4.0f * kArcHeight * t * (1.0f - t);
		Vector next = start + dir * (stepLen * i) + Vector( 0, 0, height + 8.0f );

		trace_t tr;
		UTIL_TraceLine( cur, next, MASK_SOLID_BRUSHONLY, NULL, COLLISION_GROUP_NONE, &tr );
		if ( tr.fraction < 1.0f || tr.startsolid )
			return false;

		// Make sure our trace arcs have enough room, as not to cause
		// blast jumping bots to bonk their head on a wall.
		if ( sideClearance > 0.0f )
		{
			UTIL_TraceLine( next - side, next + side, MASK_SOLID_BRUSHONLY, NULL, COLLISION_GROUP_NONE, &tr );
			if ( tr.fraction < 1.0f || tr.startsolid )
				return false;
		}

		cur = next;
	}
	return true;
}

// ----------------------------------------------------------------------
static void FindBlastJumpDirections( const Vector &origin, float sideClearance, CUtlVector< Vector > *dirs )
{
	for ( int yaw = 0; yaw < 360; yaw += 45 )
	{
		Vector dir;
		AngleVectors( QAngle( 0, yaw, 0 ), &dir );

		if ( BlastJumpTraceArcClear( origin, dir, sideClearance ) )
			dirs->AddToTail( dir );
	}
}

// ----------------------------------------------------------------------
void UpdateBlastJumpSpotGeneration()
{
	static char s_mapName[ MAX_PATH ] = "";
	static int s_areaCount = 0;
	static int s_nextArea = 0;
	static int s_lastFrame = -1;

	if ( s_lastFrame == gpGlobals->framecount )
		return;

	s_lastFrame = gpGlobals->framecount;

	const char *mapName = STRING( gpGlobals->mapname );
	if ( Q_stricmp( s_mapName, mapName ) != 0 || s_areaCount != TheNavAreas.Count() )
	{
		Q_strncpy( s_mapName, mapName, sizeof( s_mapName ) );
		s_areaCount = TheNavAreas.Count();
		s_nextArea = 0;
		g_BlastJumpSpots.RemoveAll();
		g_bBlastJumpSpotsReady = false;
	}

	if ( g_bBlastJumpSpotsReady )
		return;

	for ( int n = 0; n < tf_bot_blastjump_gen_per_frame.GetInt() && s_nextArea < TheNavAreas.Count(); ++n, ++s_nextArea )
	{
		CNavArea *area = TheNavAreas[ s_nextArea ];

		const int maxSamples = 4;
		const int samples = clamp( (int)( area->GetSizeX() * area->GetSizeY() / Square( 2.0f * kMinSpotSeparation ) ), 1, maxSamples );

		for ( int s = 0; s < samples; ++s )
		{
			const Vector origin = ( s == 0 ) ? area->GetCenter() : area->GetRandomPoint();

			if ( IsTooCloseToExistingBlastJumpSpot( origin ) )
				continue;

			// Never place spots in water
			if ( UTIL_PointContents( origin ) & MASK_WATER )
				continue;

			// Upward clearance
			trace_t upTr;
			UTIL_TraceLine( origin + Vector(0,0,8),
							origin + Vector(0,0,8 + kUpClearance),
							MASK_SOLID_BRUSHONLY, NULL, COLLISION_GROUP_NONE, &upTr );

			if ( upTr.fraction < 1.0f || upTr.startsolid )
				continue;

			CUtlVector< Vector > goodDirs;
			FindBlastJumpDirections( origin, kSideClearance, &goodDirs );
			if ( goodDirs.Count() == 0 )
			{
				FindBlastJumpDirections( origin, 0.0f, &goodDirs );
			}

			if ( goodDirs.Count() == 0 )
				continue;

			BlastJumpSpot_t &spot = g_BlastJumpSpots[ g_BlastJumpSpots.AddToTail() ];
			spot.m_origin = origin;
			spot.m_validDirs = goodDirs;
		}
	}

	if ( s_nextArea >= TheNavAreas.Count() )
	{
		g_bBlastJumpSpotsReady = true;
		DevMsg( "TFBot: Generated %d blast-jump spots\n", g_BlastJumpSpots.Count() );
	}
}

// ----------------------------------------------------------------------
void DrawBlastJumpSpots()
{
	if ( !tf_bot_debug_blastjump_spots.GetBool() )
		return;

	static float s_flLastDraw = 0.0f;
	if ( gpGlobals->curtime - s_flLastDraw < 0.25f )
		return;
	s_flLastDraw = gpGlobals->curtime;

	// Find a player to use as the “viewer”
	CBasePlayer *pViewer = UTIL_GetListenServerHost();
	if ( !pViewer )
	{
		// Fallback: First connected human or bot
		for ( int i = 1; i <= gpGlobals->maxClients; ++i )
		{
			CBasePlayer *p = UTIL_PlayerByIndex( i );
			if ( p && p->IsConnected() )
			{
				pViewer = p;
				break;
			}
		}
	}
	if ( !pViewer )
		return;

	const Vector viewerPos = pViewer->GetAbsOrigin();
	const float flMaxDistSqr = 1000.0f * 1000.0f;
	const float flDuration   = 0.3f;

	for ( int i = 0; i < g_BlastJumpSpots.Count(); ++i )
	{
		const BlastJumpSpot_t &s = g_BlastJumpSpots[i];

		// Skip anything farther than a radius of 1000
		if ( ( s.m_origin - viewerPos ).LengthSqr() > flMaxDistSqr )
			continue;

		NDebugOverlay::Sphere( s.m_origin, 12.0f, 0, 255, 0, true, flDuration );

		char szLabel[32];
		Q_snprintf( szLabel, sizeof(szLabel), "BJ %d", i );
		NDebugOverlay::Text( s.m_origin + Vector(0,0,20), szLabel, false, flDuration );

		for ( int d = 0; d < s.m_validDirs.Count(); ++d )
		{
			Vector end = s.m_origin + s.m_validDirs[d] * 200.0f + Vector(0,0,80);
			NDebugOverlay::Line( s.m_origin, end, 0, 200, 255, true, flDuration );
		}
	}
}

// ----------------------------------------------------------------------
const BlastJumpSpot_t *FindNearestUsableBlastJumpSpot( CTFBot *me, float maxRange /*=500*/,
													  const Vector *pPreferredDir /*=NULL*/,
													  float minDot /*=0.55f*/ )
{
	if ( !g_bBlastJumpSpotsReady || !me )
		return NULL;

	const BlastJumpSpot_t *best = NULL;
	float bestDistSq = maxRange * maxRange;

	for ( int i = 0; i < g_BlastJumpSpots.Count(); ++i )
	{
		const BlastJumpSpot_t &s = g_BlastJumpSpots[i];
		float distSq = ( s.m_origin - me->GetAbsOrigin() ).LengthSqr();
		if ( distSq >= bestDistSq )
			continue;

		bool bUsedByThisBot = false;
		for ( int u = 0; u < me->m_usedBlastJumpOrigins.Count(); ++u )
		{
			if ( ( s.m_origin - me->m_usedBlastJumpOrigins[u] ).LengthSqr() < ( 80.0f * 80.0f ) )
			{
				bUsedByThisBot = true;
				break;
			}
		}

		if ( bUsedByThisBot )
			continue;
		
		// We cannot see this spot from our current position, so we cannot use it.
		if ( !me->IsLineOfFireClear( s.m_origin ) )
			continue;

		if ( pPreferredDir && !pPreferredDir->IsZero() )
		{
			bool hasGoodDir = false;
			for ( int d = 0; d < s.m_validDirs.Count(); ++d )
			{
				if ( DotProduct( s.m_validDirs[d], *pPreferredDir ) >= minDot )
				{
					hasGoodDir = true;
					break;
				}
			}

			if ( !hasGoodDir )
				continue;		// Reject this spot entirely
		}

		bestDistSq = distSq;
		best = &s;
	}
	return best;
}

// ----------------------------------------------------------------------

struct EngineerBuildSpot_t
{
	Vector m_origin;
	CHandle< CTFBot > m_hClaimer;
};

static CUtlVector< EngineerBuildSpot_t >	s_engineerBuildSpots;
static bool									s_engineerBuildSpotsReady = false;

static const float kEngineerSpotSeparation	= 70.0f;
static const int   kEngineerSpotMaxCount	= 5000;

// ----------------------------------------------------------------------
static bool IsTooCloseToEngineerBuildSpot( const Vector &pos )
{
	for ( int i = 0; i < s_engineerBuildSpots.Count(); ++i )
	{
		if ( ( pos - s_engineerBuildSpots[i].m_origin ).IsLengthLessThan( kEngineerSpotSeparation ) )
			return true;
	}
	return false;
}

// ----------------------------------------------------------------------
static bool IsInsideCaptureArea( const Vector &pos )
{
	for ( int i = 0; i < ITriggerAreaCaptureAutoList::AutoList().Count(); ++i )
	{
		CTriggerAreaCapture *trigger = static_cast< CTriggerAreaCapture * >( ITriggerAreaCaptureAutoList::AutoList()[i] );

		Extent extent;
		extent.Init( trigger );
		if ( extent.Contains( pos ) )
			return true;
	}
	return false;
}

// ----------------------------------------------------------------------
static void UpdateEngineerBuildSpotGeneration()
{
	static char s_mapName[ MAX_PATH ] = "";
	static int s_areaCount = 0;
	static int s_nextArea = 0;
	static int s_lastFrame = -1;

	if ( !tf_bot_engineer_use_build_spots.GetBool() && !tf_bot_debug_engineer_build_spots.GetBool() )
		return;

	if ( s_lastFrame == gpGlobals->framecount )
		return;

	s_lastFrame = gpGlobals->framecount;

	const char *mapName = STRING( gpGlobals->mapname );
	if ( Q_stricmp( s_mapName, mapName ) != 0 || s_areaCount != TheNavAreas.Count() )
	{
		Q_strncpy( s_mapName, mapName, sizeof( s_mapName ) );
		s_areaCount = TheNavAreas.Count();
		s_nextArea = 0;
		s_engineerBuildSpots.RemoveAll();
		s_engineerBuildSpotsReady = false;
	}

	if ( s_engineerBuildSpotsReady )
		return;

	const int areasPerFrame = 25;
	for ( int n = 0; n < areasPerFrame && s_nextArea < TheNavAreas.Count(); ++n, ++s_nextArea )
	{
		CTFNavArea *area = (CTFNavArea *)TheNavAreas[ s_nextArea ];

		if ( area->HasAttributeTF( TF_NAV_SPAWN_ROOM_RED ) || area->HasAttributeTF( TF_NAV_SPAWN_ROOM_BLUE ) )
			continue;

		const float minAreaSize = 40.0f;
		if ( area->GetSizeX() < minAreaSize || area->GetSizeY() < minAreaSize )
			continue;

		const int maxSamples = 8;
		const int samples = clamp( (int)( area->GetSizeX() * area->GetSizeY() / ( kEngineerSpotSeparation * kEngineerSpotSeparation ) ), 1, maxSamples );

		for ( int s = 0; s < samples && s_engineerBuildSpots.Count() < kEngineerSpotMaxCount; ++s )
		{
			const Vector origin = ( s == 0 ) ? area->GetCenter() : area->GetRandomPoint();

			if ( IsTooCloseToEngineerBuildSpot( origin ) )
				continue;

			if ( UTIL_PointContents( origin ) & MASK_WATER )
				continue;

			if ( IsInsideCaptureArea( origin + Vector( 0, 0, HalfHumanHeight ) ) )
				continue;

			const Vector mins( -24.0f, -24.0f, 4.0f );
			const Vector maxs( 24.0f, 24.0f, 70.0f );
			trace_t tr;
			UTIL_TraceHull( origin, origin, mins, maxs, MASK_PLAYERSOLID_BRUSHONLY, NULL, COLLISION_GROUP_NONE, &tr );
			if ( tr.startsolid || tr.DidHit() )
				continue;

			EngineerBuildSpot_t &spot = s_engineerBuildSpots[ s_engineerBuildSpots.AddToTail() ];
			spot.m_origin = origin;
			spot.m_hClaimer = NULL;
		}
	}

	if ( s_nextArea >= TheNavAreas.Count() )
	{
		s_engineerBuildSpotsReady = true;
		DevMsg( "TFBot: Generated %d engineer build spots\n", s_engineerBuildSpots.Count() );
	}
}

// ----------------------------------------------------------------------
void ClaimEngineerBuildSpot( CTFBot *claimer, const Vector &origin )
{
	ReleaseEngineerBuildSpotClaims( claimer );

	EngineerBuildSpot_t *closest = NULL;
	float closestRange = 150.0f;

	for ( int i = 0; i < s_engineerBuildSpots.Count(); ++i )
	{
		const float range = ( s_engineerBuildSpots[i].m_origin - origin ).Length();
		if ( range < closestRange )
		{
			closestRange = range;
			closest = &s_engineerBuildSpots[i];
		}
	}

	if ( closest )
		closest->m_hClaimer = claimer;
}

// ----------------------------------------------------------------------
void ReleaseEngineerBuildSpotClaims( CTFBot *claimer )
{
	for ( int i = 0; i < s_engineerBuildSpots.Count(); ++i )
	{
		if ( s_engineerBuildSpots[i].m_hClaimer == claimer )
			s_engineerBuildSpots[i].m_hClaimer = NULL;
	}
}

// ----------------------------------------------------------------------
static CTFBot *GetEngineerBuildSpotOwner( const EngineerBuildSpot_t &spot )
{
	CTFBot *claimer = spot.m_hClaimer;
	if ( claimer && claimer->IsAlive() && claimer->IsPlayerClass( TF_CLASS_ENGINEER ) )
		return claimer;

	return NULL;
}

// ----------------------------------------------------------------------
static void DrawEngineerBuildSpots()
{
	const float drawInterval = 0.2f;
	const float drawDuration = 0.35f;
	const float maxDrawRange = 1500.0f;

	static float s_lastDrawTime = 0.0f;
	if ( gpGlobals->curtime >= s_lastDrawTime && gpGlobals->curtime < s_lastDrawTime + drawInterval )
		return;

	s_lastDrawTime = gpGlobals->curtime;

	CBasePlayer *viewer = UTIL_GetListenServerHost();
	if ( !viewer )
		return;

	for ( int i = 0; i < s_engineerBuildSpots.Count(); ++i )
	{
		const EngineerBuildSpot_t &spot = s_engineerBuildSpots[i];

		if ( ( spot.m_origin - viewer->GetAbsOrigin() ).IsLengthGreaterThan( maxDrawRange ) )
			continue;

		char label[ 64 ];
		CTFBot *owner = GetEngineerBuildSpotOwner( spot );
		if ( owner )
		{
			NDebugOverlay::Sphere( spot.m_origin, 16.0f, 0, 255, 40, true, drawDuration );
			Q_snprintf( label, sizeof( label ), "ENG %d [CLAIMED %s]", i, owner->GetPlayerName() );
		}
		else
		{
			NDebugOverlay::Sphere( spot.m_origin, 14.0f, 255, 140, 0, true, drawDuration );
			Q_snprintf( label, sizeof( label ), "ENG %d", i );
		}

		NDebugOverlay::Text( spot.m_origin + Vector( 0, 0, 24.0f ), label, false, drawDuration );
	}
}

// ----------------------------------------------------------------------
bool FindNearestUsableEngineerBuildSpot( CTFBot *me, const Vector &objective, Vector *spotOut )
{
	if ( !s_engineerBuildSpotsReady )
		return false;

	const float maxObjectiveRange	= 3500.0f;
	const float goodRangeMin		= 350.0f;
	const float goodRangeMax		= 1000.0f;
	const float goodRangeIdeal		= 650.0f;
	const float lastSpotRange		= 150.0f;
	const float sentrySeparation	= 250.0f;

	const int myTeam = me->GetTeamNumber();
	float objectiveIncursion = -1.0f;
	if ( TFGameRules()->GetGameType() == TF_GAMETYPE_CP )
	{
		CTFNavArea *objectiveArea = (CTFNavArea *)TheNavMesh->GetNearestNavArea( objective, false, 500.0f, true );
		if ( objectiveArea )
			objectiveIncursion = objectiveArea->GetIncursionDistance( myTeam );
	}

	CUtlVector< CBaseObject * > sentryVector;
	for ( int i = 0; i < IBaseObjectAutoList::AutoList().Count(); ++i )
	{
		CBaseObject *obj = static_cast< CBaseObject * >( IBaseObjectAutoList::AutoList()[i] );
		if ( obj->GetType() == OBJ_SENTRYGUN && !obj->IsPlacing() )
			sentryVector.AddToTail( obj );
	}

	const EngineerBuildSpot_t *goodSpot = NULL;
	const EngineerBuildSpot_t *anySpot = NULL;
	float goodScore = FLT_MAX;
	float anyScore = FLT_MAX;

	for ( int i = 0; i < s_engineerBuildSpots.Count(); ++i )
	{
		const EngineerBuildSpot_t &spot = s_engineerBuildSpots[i];

		const float objectiveRange = ( spot.m_origin - objective ).Length();
		if ( objectiveRange > maxObjectiveRange )
			continue;

		if ( !me->m_lastEngineerBuildSpot.IsZero() && ( spot.m_origin - me->m_lastEngineerBuildSpot ).IsLengthLessThan( lastSpotRange ) )
			continue;

		CTFBot *owner = GetEngineerBuildSpotOwner( spot );
		if ( owner && owner != me )
			continue;

		bool isTaken = false;
		for ( int s = 0; s < sentryVector.Count() && !isTaken; ++s )
		{
			isTaken = ( spot.m_origin - sentryVector[s]->GetAbsOrigin() ).IsLengthLessThan( sentrySeparation );
		}
		if ( isTaken )
			continue;

		const float myRangeSq = ( spot.m_origin - me->GetAbsOrigin() ).LengthSqr();

		float score = objectiveRange * objectiveRange + 0.15f * myRangeSq;
		if ( score < anyScore && IsBuildingSpaceClear( me, OBJ_SENTRYGUN, spot.m_origin ) )
		{
			anyScore = score;
			anySpot = &spot;
		}

		if ( objectiveRange < goodRangeMin || objectiveRange > goodRangeMax )
			continue;

		const float rangeError = objectiveRange - goodRangeIdeal;
		score = rangeError * rangeError + 0.02f * myRangeSq;
		if ( score >= goodScore )
			continue;

		if ( !IsBuildingSpaceClear( me, OBJ_SENTRYGUN, spot.m_origin ) )
			continue;

		if ( objectiveIncursion >= 0.0f )
		{
			CTFNavArea *spotArea = (CTFNavArea *)TheNavMesh->GetNearestNavArea( spot.m_origin, false, 120.0f, true );
			if ( !spotArea )
				continue;

			const float tooFarForward = 300.0f;
			const float spotIncursion = spotArea->GetIncursionDistance( myTeam );
			if ( spotIncursion < 0.0f || spotIncursion > objectiveIncursion + tooFarForward )
				continue;
		}

		const float sentryEyeHeight = 60.0f;
		const float targetHeight = 70.0f;
		if ( !me->IsLineOfFireClear( spot.m_origin + Vector( 0, 0, sentryEyeHeight ), objective + Vector( 0, 0, targetHeight ) ) )
			continue;

		goodScore = score;
		goodSpot = &spot;
	}

	const EngineerBuildSpot_t *bestSpot = goodSpot ? goodSpot : anySpot;
	if ( !bestSpot )
		return false;

	*spotOut = bestSpot->m_origin;
	return true;
}

// ----------------------------------------------------------------------
// Where to build around. The next checkpoint is too deep in enemy territory for those pushing the cart.
Vector GetEngineerNestAnchor( CTFBot *me )
{
	const float maxAheadOfCart = 1500.0f;

	const Vector objective = GetBestEngineerObjectiveOrigin( me );
	if ( TFGameRules()->GetGameType() == TF_GAMETYPE_ESCORT && me->GetTeamNumber() == TF_TEAM_BLUE )
	{
		CTeamTrainWatcher *trainWatcher = TFGameRules()->GetPayloadToPush( me->GetTeamNumber() );
		CBaseEntity *cart = trainWatcher ? trainWatcher->GetTrainEntity() : NULL;
		if ( cart && ( cart->GetAbsOrigin() - objective ).IsLengthGreaterThan( maxAheadOfCart ) )
			return cart->GetAbsOrigin();
	}
	return objective;
}

//---------------------------------------------------------------------------------------------
Vector GetBestEngineerObjectiveOrigin( CTFBot *me )
{
	const int myTeam = me->GetTeamNumber();

	if ( TFGameRules()->GetGameType() == TF_GAMETYPE_ESCORT )
	{
		CTeamTrainWatcher *trainWatcher = ( myTeam == TF_TEAM_BLUE )
			? TFGameRules()->GetPayloadToPush( myTeam )
			: TFGameRules()->GetPayloadToBlock( myTeam );

		if ( trainWatcher )
			return trainWatcher->GetNextCheckpointPosition();
	}

	CCaptureZone *zone = me->GetFlagCaptureZone();
	if ( zone )
		return zone->WorldSpaceCenter();

	CTeamControlPointMaster *master = g_hControlPointMasters.Count() ? g_hControlPointMasters[0].Get() : NULL;
	if ( !master )
		return me->GetAbsOrigin();

	CUtlVector< CTeamControlPoint * > pointVector;
	for ( int i = 0; i < master->GetNumPoints(); ++i )
	{
		CTeamControlPoint *point = master->GetControlPoint( i );
		if ( point && master->IsInRound( point ) )
			pointVector.AddToTail( point );
	}

	CTeamControlPoint *myPoint = me->GetMyControlPoint();

	if ( TFGameRules()->IsAttackDefenseMode() )
	{
		if ( myPoint && pointVector.HasElement( myPoint ) )
			return myPoint->GetAbsOrigin();

		for ( int i = 0; i < pointVector.Count(); ++i )
		{
			if ( pointVector[i]->GetOwner() != TF_TEAM_BLUE )
				return pointVector[i]->GetAbsOrigin();
		}
	}

	const int enemyTeam = ( myTeam == TF_TEAM_BLUE ) ? TF_TEAM_RED : TF_TEAM_BLUE;
	CTeamControlPoint *ourFrontPoint = NULL;
	CTeamControlPoint *enemyFrontPoint = NULL;
	float closestRange = FLT_MAX;

	for ( int i = 0; i < pointVector.Count(); ++i )
	{
		if ( pointVector[i]->GetOwner() != myTeam )
			continue;

		for ( int j = 0; j < pointVector.Count(); ++j )
		{
			if ( pointVector[j]->GetOwner() != enemyTeam )
				continue;

			const float range = ( pointVector[i]->GetAbsOrigin() - pointVector[j]->GetAbsOrigin() ).Length();
			if ( range < closestRange )
			{
				closestRange = range;
				ourFrontPoint = pointVector[i];
				enemyFrontPoint = pointVector[j];
			}
		}
	}

	Vector front = me->GetAbsOrigin();
	if ( ourFrontPoint )
		front = ( ourFrontPoint->GetAbsOrigin() + enemyFrontPoint->GetAbsOrigin() ) / 2.0f;

	CTeamControlPoint *neutralPoint = NULL;
	closestRange = FLT_MAX;

	for ( int i = 0; i < pointVector.Count(); ++i )
	{
		if ( pointVector[i]->GetOwner() != TEAM_UNASSIGNED )
			continue;

		const float range = ( pointVector[i]->GetAbsOrigin() - front ).Length();
		if ( range < closestRange )
		{
			closestRange = range;
			neutralPoint = pointVector[i];
		}
	}

	if ( neutralPoint )
		return neutralPoint->GetAbsOrigin();

	if ( ourFrontPoint )
		return ourFrontPoint->GetAbsOrigin();

	return myPoint ? myPoint->GetAbsOrigin() : me->GetAbsOrigin();
}

//-----------------------------------------------------------------------------
bool LoadScript( const char *pszFilename, CUtlVector< CUtlString > &outLines, CBaseEntity *pKiller = NULL, CBaseEntity *pVictim = NULL, CBaseEntity *pTeammate = NULL, CBaseEntity *pSelf = NULL )
{
	outLines.RemoveAll();

	if ( !pszFilename || !*pszFilename )
		return false;

	FileHandle_t hFile = filesystem->Open( pszFilename, "r", "GAME" );
	if ( hFile == FILESYSTEM_INVALID_HANDLE )
	{
		Warning( "CTFBot: Could not open file '%s'\n", pszFilename );
		return false;
	}

    // Get the name of the guy who killed us
	const char *pszKillerName = "NULL! KILLER NOT FOUND"; // Default fallback if no killer
	if ( pKiller && pKiller->IsPlayer() )
	{
		pszKillerName = ( (CBasePlayer*)pKiller)->GetPlayerName();
	}

    // Get the name of the guy we killed
	const char *pszVictimName = "NULL! VICTIM NOT FOUND"; // Default fallback if no victim
	if ( pVictim && pVictim->IsPlayer() )
	{
		pszVictimName = ( (CBasePlayer*)pVictim)->GetPlayerName();
	}

    // Get the name of the teammate we're praising
	const char *pszTeammateName = "NULL! TEAMMATE NOT FOUND"; // Default fallback if no teammate
	if ( pTeammate && pTeammate->IsPlayer() )
	{
		pszTeammateName = ( (CBasePlayer*)pTeammate)->GetPlayerName();
	}

	// Team name
	const char *pszOurTeam   = "Spectator";
	const char *pszEnemyTeam = "Spectator";
	if ( pSelf && pSelf->IsPlayer() )
	{
		CTFPlayer *pPlayer = ToTFPlayer( pSelf );
		int iTeam = pPlayer->GetTeamNumber();

		if ( iTeam == TF_TEAM_RED )
		{
			pszOurTeam   = ( RandomInt( 0, 1 ) == 0 ) ? "Red"  : "RED";
			pszEnemyTeam = ( RandomInt( 0, 1 ) == 0 ) ? "Blu"  : "Blue";
		}
		else if ( iTeam == TF_TEAM_BLUE )
		{
			pszOurTeam   = ( RandomInt( 0, 1 ) == 0 ) ? "Blu"  : "Blue";
			pszEnemyTeam = ( RandomInt( 0, 1 ) == 0 ) ? "Red"  : "RED";
		}
	}

	char szLine[512];
	while ( !filesystem->EndOfFile( hFile ) )
	{
		if ( filesystem->ReadLine( szLine, sizeof( szLine ), hFile ) )
		{
			int len = Q_strlen( szLine );
			while ( len > 0 && ( szLine[len-1] == '\n' || szLine[len-1] == '\r' ) )
			{
				szLine[--len] = '\0';
			}

			// Commented out as I fear it'll be unreliable if the player has // or # at the start of their name.
			// Just don't put comments in the bot scripts. They'll send them in chat if you do. -MEDAL
			//
			// Skip comments
			//if ( szLine[0] == '#' || szLine[0] == '/' )
			//	continue;

			// Line is blank (0 characters)
			if ( len == 0 )
				continue;

            char szBuffer[512];
            Q_strncpy( szBuffer, szLine, sizeof( szBuffer ) );

			// Replace [killer] with our killer's name
            if ( Q_stristr( szBuffer, "[killer]" ) )
            {
                char szTemp[512];
                Q_StrSubst( szBuffer, "[killer]", pszKillerName, szTemp, sizeof( szTemp ) );
                Q_strncpy( szBuffer, szTemp, sizeof( szBuffer ) );
            }

			// Replace [victim] with our victim's name
            if ( Q_stristr( szBuffer, "[victim]" ) )
            {
                char szTemp[512];
                Q_StrSubst( szBuffer, "[victim]", pszVictimName, szTemp, sizeof( szTemp ) );
                Q_strncpy( szBuffer, szTemp, sizeof( szBuffer ) );
            }

			// Replace [teammate] with the teammate's name we're praising
            if ( Q_stristr( szBuffer, "[teammate]" ) )
            {
                char szTemp[512];
                Q_StrSubst( szBuffer, "[teammate]", pszTeammateName, szTemp, sizeof( szTemp ) );
                Q_strncpy( szBuffer, szTemp, sizeof( szBuffer ) );
            }

			// Replace [ourteam] with the name of our team
			if ( Q_stristr( szBuffer, "[ourteam]" ) )
			{
				char szTemp[512];
				Q_StrSubst( szBuffer, "[ourteam]", pszOurTeam, szTemp, sizeof( szTemp ) );
				Q_strncpy( szBuffer, szTemp, sizeof( szBuffer ) );
			}

			// Replace [enemyteam] with the name of the opposite team
			if ( Q_stristr( szBuffer, "[enemyteam]" ) )
			{
				char szTemp[512];
				Q_StrSubst( szBuffer, "[enemyteam]", pszEnemyTeam, szTemp, sizeof( szTemp ) );
				Q_strncpy( szBuffer, szTemp, sizeof( szBuffer ) );
			}

            outLines.AddToTail( szBuffer );
		}
	}

	filesystem->Close( hFile );

	// Shuffle our lines
	for ( int i = outLines.Count() - 1; i > 0; --i )
	{
		int j = RandomInt( 0, i );
		if ( i != j )
		{
			CUtlString temp = outLines[i];
			outLines[i] = outLines[j];
			outLines[j] = temp;
		}
	}

	return outLines.Count() > 0;
}


//-----------------------------------------------------------------------------------------------------
bool IsPlayerClassname( const char *string )
{
	for ( int i = TF_CLASS_SCOUT; i < TF_CLASS_COUNT_ALL; ++i )
	{
		if ( !stricmp( string, GetPlayerClassData( i )->m_szClassName ) )
		{
			return true;
		}
	}

	return false;
}


//-----------------------------------------------------------------------------------------------------
bool IsTeamName( const char *string )
{
	if ( !stricmp( string, "red" ) )
		return true;

	if ( !stricmp( string, "blue" ) )
		return true;

	return false;
}


//-----------------------------------------------------------------------------------------------------
CTFBot::DifficultyType StringToDifficultyLevel( const char *string )
{
	if ( !stricmp( string, "easy" ) )
		return CTFBot::EASY;

	if ( !stricmp( string, "normal" ) )
		return CTFBot::NORMAL;

	if ( !stricmp( string, "hard" ) )
		return CTFBot::HARD;

	if ( !stricmp( string, "expert" ) )
		return CTFBot::EXPERT;

	return CTFBot::UNDEFINED;
}


//-----------------------------------------------------------------------------------------------------
const char *DifficultyLevelToString( CTFBot::DifficultyType skill )
{
	switch( skill )
	{
	case CTFBot::EASY:		return "Easy ";
	case CTFBot::NORMAL:	return "Normal ";
	case CTFBot::HARD:		return "Hard ";
	case CTFBot::EXPERT:	return "Expert ";
	}

	return "Undefined ";
}


/*
//-----------------------------------------------------------------------------------------------------
const char *GetRandomBotName( void )
{
	static const char *nameList[] =
	{
		"Chucklenuts",
		"CryBaby",
		"WITCH",
		"ThatGuy",
		"Still Alive",
		"Hat-Wearing MAN",
		"Me",
		"Numnutz",
		"H@XX0RZ",
		"The G-Man",
		"Chell",
		"The Combine",
		"Totally Not A Bot",
		"Pow!",
		"Zepheniah Mann",
		"THEM",
		"LOS LOS LOS",
		"10001011101",
		"DeadHead",
		"ZAWMBEEZ",
		"MindlessElectrons",
		"TAAAAANK!",
		"The Freeman",
		"Black Mesa",
		"Soulless",
		"CEDA",
		"BeepBeepBoop",
		"NotMe",
		"CreditToTeam",
		"BoomerBile",
		"Someone Else",
		"Mann Co.",
		"Dog",
		"Kaboom!",
		"AmNot",
		"0xDEADBEEF",
		"HI THERE",
		"SomeDude",
		"GLaDOS",
		"Hostage",
		"Headful of Eyeballs",
		"CrySomeMore",
		"Aperture Science Prototype XR7",
		"Humans Are Weak",
		"AimBot",
		"C++",
		"GutsAndGlory!",
		"Nobody",
		"Saxton Hale",
		"RageQuit",
		"Screamin' Eagles",

		"Ze Ubermensch",
		"Maggot",
		"CRITRAWKETS",
		"Herr Doktor",
		"Gentlemanne of Leisure",
		"Companion Cube",
		"Target Practice",
		"One-Man Cheeseburger Apocalypse",
		"Crowbar",
		"Delicious Cake",
		"IvanTheSpaceBiker",
		"I LIVE!",
		"Cannon Fodder",

		"trigger_hurt",
		"Nom Nom Nom",
		"Divide by Zero",
		"GENTLE MANNE of LEISURE",
		"MoreGun",
		"Tiny Baby Man",
		"Big Mean Muther Hubbard",
		"Force of Nature",

		"Crazed Gunman",
		"Grim Bloody Fable",
		"Poopy Joe",
		"A Professional With Standards",
		"Freakin' Unbelievable",
		"SMELLY UNFORTUNATE",
		"The Administrator",
		"Mentlegen",

		"Archimedes!",
		"Ribs Grow Back",
		"It's Filthy in There!",
		"Mega Baboon",
		"Kill Me",
		"Glorified Toaster with Legs",

		NULL
	};
	static int nameCount = 0;
	static int nameIndex = 0;

	if ( nameCount == 0 )
	{
		for( ; nameList[ nameCount ]; ++nameCount );

		// randomize the initial index
		nameIndex = RandomInt( 0, nameCount-1 );
	}

	const char *name = nameList[ nameIndex++ ];

	if ( nameIndex >= nameCount )
		nameIndex = 0;

	return name;
}
*/

//-----------------------------------------------------------------------------
const char *GetRandomBotName()
{
	static CUtlVector< CUtlString > s_Names;
	static bool s_bLoaded = false;

	if ( !s_bLoaded )
	{
		s_bLoaded = true;
		LoadScript( "scripts/bot/bot_names.txt", s_Names );
	}

	if ( s_Names.Count() == 0 )
		return "NULL! NAMES FILE EMPTY";

	return s_Names[ RandomInt( 0, s_Names.Count() - 1 ) ].Get();
}

//-----------------------------------------------------------------------------------------------------
void CreateBotName( int iTeam, int iClassIndex, CTFBot::DifficultyType skill, char* pBuffer, int iBufferSize )
{
	char szBotNameBuffer[256];
	char szEnemyOrFriendlyString[256];

	const char *pFriendlyOrEnemyTitle = "";
	const char *pDifficultyString = tf_bot_prefix_name_with_difficulty.GetBool()
		? DifficultyLevelToString( skill )
		: "";

	// @note (Tom Bui): it is okay to get localized name in training, since we should be on a listen server
	if ( TFGameRules()->IsInTraining() )
	{
		// get the friendly/enemy title
		const char *pBotTitle = NULL;
		if ( iTeam != TEAM_UNASSIGNED )
		{
			int iHumanTeam = TFGameRules()->GetAssignedHumanTeam();
			if ( iHumanTeam != TEAM_ANY )
			{
				pBotTitle = ( iHumanTeam == iTeam ) ? "#TF_Bot_Title_Friendly" : "#TF_Bot_Title_Enemy";
			}
		}

		wchar_t *pLocalizedTitle = pBotTitle ? g_pVGuiLocalize->Find( pBotTitle ) : NULL;
		if ( pLocalizedTitle )
		{
			g_pVGuiLocalize->ConvertUnicodeToANSI( pLocalizedTitle, szEnemyOrFriendlyString, sizeof( szEnemyOrFriendlyString ) );
			pFriendlyOrEnemyTitle = szEnemyOrFriendlyString;
		}

		// get the class name
		wchar_t *pLocalizedName = NULL;
		if ( iClassIndex >= TF_FIRST_NORMAL_CLASS && iClassIndex < TF_LAST_NORMAL_CLASS )
		{
			pLocalizedName = g_pVGuiLocalize->Find( g_aPlayerClassNames[ iClassIndex ] );
		}
		else
		{
			pLocalizedName = g_pVGuiLocalize->Find( "#TF_Bot_Generic_ClassName" );
		}
		g_pVGuiLocalize->ConvertUnicodeToANSI( pLocalizedName, szBotNameBuffer, sizeof( szBotNameBuffer ) );

		CFmtStr name( "%s%s%s", pDifficultyString, pFriendlyOrEnemyTitle, szBotNameBuffer );
		Q_strncpy( pBuffer, name.Access(), iBufferSize );
		return;
	}

	// Collect names currently claimed by connected players
	CUtlVector< const char * > usedNames;
	for ( int i = 1; i <= gpGlobals->maxClients; ++i )
	{
		CBasePlayer *pPlayer = UTIL_PlayerByIndex( i );
		if ( !pPlayer || !pPlayer->IsConnected() )
			continue;

		const char *pszName = pPlayer->GetPlayerName();
		if ( pszName && *pszName )
			usedNames.AddToTail( pszName );
	}

	const int kMaxAttempts = 64; // The max amount of times the bot will attempt to find a name. it shouldn't actually hit this limit EVER. But, ya know.
	for ( int attempt = 0; attempt < kMaxAttempts; ++attempt )
	{
		const char *pBaseName = GetRandomBotName();
		CFmtStr candidate( "%s%s%s", pDifficultyString, pFriendlyOrEnemyTitle, pBaseName );

		bool bAlreadyUsed = false;
		for ( int u = 0; u < usedNames.Count(); ++u )
		{
			if ( FStrEq( candidate.Access(), usedNames[u] ) )
			{
				bAlreadyUsed = true;
				break;
			}
		}

		if ( !bAlreadyUsed )
		{
			Q_strncpy( pBuffer, candidate.Access(), iBufferSize );
			return;
		}
	}

	// Fallback: If literally everything is somehow taken, just choose a random name, whether or not it's already claimed.
	const char *pBaseName = GetRandomBotName();
	CFmtStr fallback( "%s%s%s", pDifficultyString, pFriendlyOrEnemyTitle, pBaseName );
	Q_strncpy( pBuffer, fallback.Access(), iBufferSize );
}


//-----------------------------------------------------------------------------------------------------
extern ConVar tf_mvm_defenders_team_size;
CON_COMMAND_F( tf_bot_add, "Add a bot.", FCVAR_GAMEDLL )
{
	// Listenserver host or rcon access only!
	if ( !UTIL_IsCommandIssuedByServerAdmin() )
		return;

	bool bQuotaManaged = true;
	int botCount = 1;
	const char *classname = NULL;
	const char *teamname = "auto";
	const char *pszBotNameViaArg = NULL;
	CTFBot::DifficultyType skill = clamp( (CTFBot::DifficultyType)tf_bot_difficulty.GetInt(), CTFBot::EASY, CTFBot::EXPERT );

	int i;
	for( i=1; i<args.ArgC(); ++i )
	{
		CTFBot::DifficultyType trySkill = StringToDifficultyLevel( args.Arg(i) );
		int nArgAsInteger = atoi( args.Arg(i) );

		// each argument could be a classname, a team, a difficulty level, a count, or a name
		if ( IsPlayerClassname( args.Arg(i) ) )
		{
			classname = args.Arg(i);
		}
		else if ( IsTeamName( args.Arg(i) ) )
		{
			teamname = args.Arg(i);
		}
		else if ( !stricmp( args.Arg( i ), "noquota" ) )
		{
			bQuotaManaged = false;
		}
		else if ( trySkill != CTFBot::UNDEFINED )
		{
			skill = trySkill;
		}
		else if ( nArgAsInteger > 0 )
		{
			botCount = nArgAsInteger;
			pszBotNameViaArg = NULL; // can't have a custom name if spawning multiple bots
		}
		else if ( botCount == 1 )
		{
			pszBotNameViaArg = args.Arg( i );
		}
		else
		{
			Warning( "Invalid argument '%s'\n", args.Arg(i) );
		}
	}

	// cvar can override classname
	classname = FStrEq( tf_bot_force_class.GetString(), "" ) ? classname : tf_bot_force_class.GetString();
	int iClassIndex = classname ? GetClassIndexFromString( classname ) : TF_CLASS_UNDEFINED;

	int iTeam = TEAM_UNASSIGNED;
	if ( FStrEq( teamname, "red" ) )
	{
		iTeam = TF_TEAM_RED;
	}
	else if ( FStrEq( teamname, "blue" ) )
	{
		iTeam = TF_TEAM_BLUE;
	}

	if ( TFGameRules()->IsInTraining() )
	{
		skill = CTFBot::EASY;
	}

    if ( TFGameRules() && TFGameRules()->IsMannVsMachineMode() && iTeam == TF_TEAM_RED )
	{
		int nCurrentDefenders = 0;
		for ( int j = 1; j <= gpGlobals->maxClients; ++j )
		{
			CTFPlayer *pPlayer = ToTFPlayer( UTIL_PlayerByIndex( j ) );
			if ( !pPlayer || !pPlayer->IsConnected() )
				continue;

			if ( pPlayer->GetTeamNumber() == TF_TEAM_RED )
				++nCurrentDefenders;
		}

		const int maxDefenders = tf_mvm_defenders_team_size.GetInt();
		const int remaining = MAX( 0, maxDefenders - nCurrentDefenders );

		if ( botCount > remaining )
		{
			botCount = remaining;
		}

		if ( botCount <= 0 )
			return;
	}
	
	char name[256];
	int iNumAdded = 0;
	for( i=0; i<botCount; ++i )
	{
		CTFBot *pBot = NULL;
		const char *pszBotName = NULL;

		if ( !pszBotNameViaArg )
		{
			CreateBotName( iTeam, iClassIndex, skill, name, sizeof(name) );
			pszBotName = name;
		}
		else
		{
			pszBotName = pszBotNameViaArg;
		}

		pBot = NextBotCreatePlayerBot< CTFBot >( pszBotName );

		if ( pBot ) 
		{
			if ( bQuotaManaged )
			{
				pBot->SetAttribute( CTFBot::QUOTA_MANANGED );
			}

			pBot->HandleCommand_JoinTeam( teamname );

			pBot->SetDifficulty( skill );

			// if no class is set, auto-select one
			const char *thisClassname = classname ? classname : pBot->GetNextSpawnClassname();
			pBot->HandleCommand_JoinClass( thisClassname );

			// set up a proper name now that we are in training
			if ( TFGameRules()->IsInTraining() )
			{
				CreateBotName( pBot->GetTeamNumber(), pBot->GetPlayerClass()->GetClassIndex(), skill, name, sizeof(name) );
				engine->SetFakeClientConVarValue( pBot->edict(), "name", name );
			}

			++iNumAdded;
		}
	}

	if ( bQuotaManaged )
	{
		TheTFBots().OnForceAddedBots( iNumAdded );
	}
}


//-----------------------------------------------------------------------------------------------------
CON_COMMAND_F( tf_bot_kick, "Remove a TFBot by name, or all bots (\"all\").", FCVAR_GAMEDLL )
{
	// Listenserver host or rcon access only!
	if ( !UTIL_IsCommandIssuedByServerAdmin() )
		return;

	if ( args.ArgC() < 2 )
	{
		DevMsg( "%s <bot name>, \"red\", \"blue\", or \"all\"> <optional: \"moveToSpectatorTeam\"> \n", args.Arg(0) );
		return;
	}

	bool bMoveToSpectatorTeam = false;
	int iTeam = TEAM_UNASSIGNED;
	int i;
	const char *pPlayerName = "";
	for( i=1; i<args.ArgC(); ++i )
	{
		// each argument could be a classname, a team, or a count
		if ( FStrEq( args.Arg(i), "red" ) )
		{
			iTeam = TF_TEAM_RED;
		}
		else if ( FStrEq( args.Arg(i), "blue" ) )
		{
			iTeam = TF_TEAM_BLUE;
		}
		else if ( FStrEq( args.Arg(i), "all" ) )
		{
			iTeam = TEAM_ANY;
		}
		else if ( FStrEq( args.Arg(i), "moveToSpectatorTeam" ) )
		{
			bMoveToSpectatorTeam = true;
		}
		else 
		{
			pPlayerName = args.Arg(i);
		}
	}

	int iNumKicked = 0;
	for( int i=1; i<=gpGlobals->maxClients; ++i )
	{
		CBasePlayer *player = static_cast<CBasePlayer *>( UTIL_PlayerByIndex( i ) );

		if ( !player )
			continue;

		if ( FNullEnt( player->edict() ) )
			continue;

		if ( player->MyNextBotPointer() )
		{
			if ( iTeam == TEAM_ANY ||
				 FStrEq( pPlayerName, player->GetPlayerName() ) ||
				 ( player->GetTeamNumber() == iTeam ) ||
				 ( player->GetTeamNumber() == iTeam ) )
			{
				if ( bMoveToSpectatorTeam )
				{
					player->ChangeTeam( TEAM_SPECTATOR, false, true );
				}
				else
				{
					engine->ServerCommand( UTIL_VarArgs( "kickid %d\n", player->GetUserID() ) );
				}
				CTFBot* pBot = dynamic_cast< CTFBot* >( player );
				if ( pBot && pBot->HasAttribute( CTFBot::QUOTA_MANANGED ) )
				{
					++iNumKicked;
				}				
			}
		}
	}
	TheTFBots().OnForceKickedBots( iNumKicked );
}


//-----------------------------------------------------------------------------------------------------
CON_COMMAND_F( tf_bot_kill, "Kill a TFBot by name, or all bots (\"all\").", FCVAR_GAMEDLL )
{
	// Listenserver host or rcon access only!
	if ( !UTIL_IsCommandIssuedByServerAdmin() )
		return;

	if ( args.ArgC() < 2 )
	{
		DevMsg( "%s <bot name>, \"red\", \"blue\", or \"all\"> <optional: \"moveToSpectatorTeam\"> \n", args.Arg(0) );
		return;
	}

	int iTeam = TEAM_UNASSIGNED;
	int i;
	const char *pPlayerName = "";
	for( i=1; i<args.ArgC(); ++i )
	{
		// each argument could be a classname, a team, or a count
		if ( FStrEq( args.Arg(i), "red" ) )
		{
			iTeam = TF_TEAM_RED;
		}
		else if ( FStrEq( args.Arg(i), "blue" ) )
		{
			iTeam = TF_TEAM_BLUE;
		}
		else if ( FStrEq( args.Arg(i), "all" ) )
		{
			iTeam = TEAM_ANY;
		}
		else if ( FStrEq( args.Arg(i), "moveToSpectatorTeam" ) )
		{
			// bMoveToSpectatorTeam = true;
		}
		else 
		{
			pPlayerName = args.Arg(i);
		}
	}

	for( int i=1; i<=gpGlobals->maxClients; ++i )
	{
		CBasePlayer *player = static_cast<CBasePlayer *>( UTIL_PlayerByIndex( i ) );

		if ( !player )
			continue;

		if ( FNullEnt( player->edict() ) )
			continue;

		if ( player->MyNextBotPointer() )
		{
			if ( iTeam == TEAM_ANY ||
				FStrEq( pPlayerName, player->GetPlayerName() ) ||
				( player->GetTeamNumber() == iTeam ) ||
				( player->GetTeamNumber() == iTeam ) )
			{
				CTakeDamageInfo info( player, player, 9999999.9f, DMG_ENERGYBEAM, TF_DMG_CUSTOM_NONE );
				player->TakeDamage( info );
			}
		}
	}
}

//-----------------------------------------------------------------------------------------------------
void CMD_BotWarpTeamToMe( void )
{
	CBasePlayer *player = UTIL_GetListenServerHost();
	if ( !player )
		return;

	CTeam *myTeam = player->GetTeam();
	for( int i=0; i<myTeam->GetNumPlayers(); ++i )
	{
		if ( !myTeam->GetPlayer(i)->IsAlive() )
			continue;

		myTeam->GetPlayer(i)->SetAbsOrigin( player->GetAbsOrigin() );
	}
}
static ConCommand tf_bot_warp_team_to_me( "tf_bot_warp_team_to_me", CMD_BotWarpTeamToMe, "", FCVAR_GAMEDLL | FCVAR_CHEAT );


//-----------------------------------------------------------------------------------------------------
IMPLEMENT_INTENTION_INTERFACE( CTFBot, CTFBotMainAction );


//-----------------------------------------------------------------------------------------------------
LINK_ENTITY_TO_CLASS( tf_bot, CTFBot );

//-----------------------------------------------------------------------------------------------------
BEGIN_ENT_SCRIPTDESC( CTFBot, CTFPlayer, "Beep boop beep boop :3" )
DEFINE_SCRIPTFUNC_NAMED( SetAttribute, "AddBotAttribute", "Sets attribute flags on this TFBot" )
DEFINE_SCRIPTFUNC_NAMED( ClearAttribute, "RemoveBotAttribute", "Removes attribute flags on this TFBot" )
DEFINE_SCRIPTFUNC_NAMED( ClearAllAttributes, "ClearAllBotAttributes", "Clears all attribute flags on this TFBot" )
DEFINE_SCRIPTFUNC_NAMED( HasAttribute, "HasBotAttribute", "Checks if this TFBot has the given attributes" )

DEFINE_SCRIPTFUNC_NAMED( AddTag, "AddBotTag", "Adds a bot tag" )
DEFINE_SCRIPTFUNC_NAMED( RemoveTag, "RemoveBotTag", "Removes a bot tag" )
DEFINE_SCRIPTFUNC_NAMED( ClearTags, "ClearAllBotTags", "Clears bot tags" )
DEFINE_SCRIPTFUNC_NAMED( HasTag, "HasBotTag", "Checks if this TFBot has the given bot tag" )

DEFINE_SCRIPTFUNC_NAMED( SetWeaponRestriction, "AddWeaponRestriction", "Adds weapon restriction flags" )
DEFINE_SCRIPTFUNC_NAMED( RemoveWeaponRestriction, "RemoveWeaponRestriction", "Removes weapon restriction flags" )
DEFINE_SCRIPTFUNC_NAMED( ClearWeaponRestrictions, "ClearAllWeaponRestrictions", "Removes all weapon restriction flags" )
DEFINE_SCRIPTFUNC_NAMED( HasWeaponRestriction, "HasWeaponRestriction", "Checks if this TFBot has the given weapon restriction flags" )

DEFINE_SCRIPTFUNC_WRAPPED( IsWeaponRestricted, "Checks if the given weapon is restricted for use on the bot" )

DEFINE_SCRIPTFUNC_WRAPPED( GetDifficulty, "Returns the bot's difficulty level" )
DEFINE_SCRIPTFUNC_WRAPPED( SetDifficulty, "Sets the bots difficulty level" )
DEFINE_SCRIPTFUNC_WRAPPED( IsDifficulty, "Returns true/false if the bot's difficulty level matches." )

DEFINE_SCRIPTFUNC_WRAPPED( GetHomeArea, "Sets the home nav area of the bot" )
DEFINE_SCRIPTFUNC_WRAPPED( SetHomeArea, "Returns the home nav area of the bot -- may be nil." )

DEFINE_SCRIPTFUNC_WRAPPED( DelayedThreatNotice, "" )
DEFINE_SCRIPTFUNC( UpdateDelayedThreatNotices, "" )

DEFINE_SCRIPTFUNC( SetMaxVisionRangeOverride, "Sets max vision range override for the bot" )
DEFINE_SCRIPTFUNC( GetMaxVisionRangeOverride, "Gets the max vision range override for the bot" )

DEFINE_SCRIPTFUNC( SetScaleOverride, "Sets the scale override for the bot" )

DEFINE_SCRIPTFUNC( SetAutoJump, "Sets if the bot should automatically jump" )
DEFINE_SCRIPTFUNC( ShouldAutoJump, "Returns if the bot should automatically jump" )

DEFINE_SCRIPTFUNC( ShouldQuickBuild, "Returns if the bot should build instantly" )
DEFINE_SCRIPTFUNC( SetShouldQuickBuild, "Sets if the bot should build instantly" )

DEFINE_SCRIPTFUNC_WRAPPED( GetNearestKnownSappableTarget, "Gets the nearest known sappable target" )
DEFINE_SCRIPTFUNC_WRAPPED( GenerateAndWearItem, "Give me an item!" )
DEFINE_SCRIPTFUNC_WRAPPED(HandleLoadout, "Give a bot a randomized loadout.")

DEFINE_SCRIPTFUNC( IsInASquad, "Checks if we are in a squad" )
DEFINE_SCRIPTFUNC( LeaveSquad, "Makes us leave the current squad (if any)" )
DEFINE_SCRIPTFUNC( GetSquadFormationError, "Gets our formation error coefficient." )
DEFINE_SCRIPTFUNC( SetSquadFormationError, "Sets our formation error coefficient." )
DEFINE_SCRIPTFUNC_WRAPPED( DisbandCurrentSquad, "Forces the current squad to be entirely disbanded by everyone" )
DEFINE_SCRIPTFUNC_WRAPPED( FindVantagePoint, "Get the nav area of the closest vantage point (within distance)" )

DEFINE_SCRIPTFUNC_WRAPPED( SetAttentionFocus, "Sets our current attention focus to this entity" )
DEFINE_SCRIPTFUNC_WRAPPED( IsAttentionFocusedOn, "Is our attention focused on this entity" )
DEFINE_SCRIPTFUNC( ClearAttentionFocus, "Clear current focus" )
DEFINE_SCRIPTFUNC( IsAttentionFocused, "Is our attention focused right now?" )

DEFINE_SCRIPTFUNC( IsAmmoLow, "" )
DEFINE_SCRIPTFUNC( IsAmmoFull, "" )

DEFINE_SCRIPTFUNC_WRAPPED( GetSpawnArea, "Return the nav area of where we spawned" )

DEFINE_SCRIPTFUNC( PressFireButton, "" )
DEFINE_SCRIPTFUNC( PressAltFireButton, "" )
DEFINE_SCRIPTFUNC( PressSpecialFireButton, "" )

DEFINE_SCRIPTFUNC( GetBotId, "Get this bot's id" )
DEFINE_SCRIPTFUNC( FlagForUpdate, "Flag this bot for update" )
DEFINE_SCRIPTFUNC( IsFlaggedForUpdate, "Is this bot flagged for update" )
DEFINE_SCRIPTFUNC( GetTickLastUpdate, "Get last update tick" )
DEFINE_SCRIPTFUNC_WRAPPED( GetLocomotionInterface, "Get this bot's locomotion interface" )
DEFINE_SCRIPTFUNC_WRAPPED( GetBodyInterface, "Get this bot's body interface" )
DEFINE_SCRIPTFUNC_WRAPPED( GetIntentionInterface, "Get this bot's intention interface" )
DEFINE_SCRIPTFUNC_WRAPPED( GetVisionInterface, "Get this bot's vision interface" )
DEFINE_SCRIPTFUNC_WRAPPED( IsEnemy, "Return true if given entity is our enemy" )
DEFINE_SCRIPTFUNC_WRAPPED( IsFriend, "Return true if given entity is our friend" )
DEFINE_SCRIPTFUNC( IsImmobile, "Return true if we haven't moved in awhile" )
DEFINE_SCRIPTFUNC( GetImmobileDuration, "How long have we been immobile" )
DEFINE_SCRIPTFUNC( ClearImmobileStatus, "Clear immobile status" )
DEFINE_SCRIPTFUNC( GetImmobileSpeedThreshold, "Return units/second below which this actor is considered immobile" )

DEFINE_SCRIPTFUNC_NAMED( ScriptGetAllTags, "GetAllBotTags", "Get all bot tags" )

DEFINE_SCRIPTFUNC_WRAPPED( SetMission, "Set this bot's current mission to the given mission" )
DEFINE_SCRIPTFUNC_WRAPPED( SetPrevMission, "Set this bot's previous mission to the given mission" )
DEFINE_SCRIPTFUNC_WRAPPED( GetMission, "Get this bot's current mission" )
DEFINE_SCRIPTFUNC_WRAPPED( GetPrevMission, "Get this bot's previous mission" )
DEFINE_SCRIPTFUNC_WRAPPED( HasMission, "Return true if the given mission is this bot's current mission" )
DEFINE_SCRIPTFUNC( IsOnAnyMission, "Return true if this bot has a current mission" )
DEFINE_SCRIPTFUNC_WRAPPED( SetMissionTarget, "Set this bot's mission target to the given entity" )
DEFINE_SCRIPTFUNC_WRAPPED( GetMissionTarget, "Get this bot's current mission target" )

DEFINE_SCRIPTFUNC_WRAPPED( SetBehaviorFlag, "Set the given behavior flag(s) for this bot" )
DEFINE_SCRIPTFUNC_WRAPPED( ClearBehaviorFlag, "Clear the given behavior flag(s) for this bot" )
DEFINE_SCRIPTFUNC_WRAPPED( IsBehaviorFlagSet, "Return true if the given behavior flag(s) are set for this bot" )

DEFINE_SCRIPTFUNC_WRAPPED( SetActionPoint, "Set the given action point for this bot" )
DEFINE_SCRIPTFUNC_WRAPPED( GetActionPoint, "Get the given action point for this bot" )

END_SCRIPTDESC();

//-----------------------------------------------------------------------------------------------------
/**
 * Allocate a bot and bind it to the edict
 */
CBasePlayer *CTFBot::AllocatePlayerEntity( edict_t *edict, const char *playerName )
{
	CBasePlayer::s_PlayerEdict = edict;
	return static_cast< CBasePlayer * >( CreateEntityByName( "tf_bot" ) );
}


//-----------------------------------------------------------------------------------------------------
void CTFBot::PressFireButton( float duration )
{
	// can't fire if stunned
	// @todo Tom Bui: Eventually, we'll probably want to check the actual weapon for supress fire
	if ( m_Shared.IsControlStunned() || m_Shared.IsLoserStateStunned() || HasAttribute( CTFBot::SUPPRESS_FIRE ) )
	{
		ReleaseFireButton();
		return;
	}

	// Heavy Bot: Hey, we're out of ammo, dumbass. Unrev. We can't shoot anymore.
    if ( IsPlayerClass( TF_CLASS_HEAVYWEAPONS ) )
	{
		CTFWeaponBase *pWeapon = m_Shared.GetActiveTFWeapon();
		if ( pWeapon && pWeapon->GetWeaponID() == TF_WEAPON_MINIGUN && GetAmmoCount( TF_AMMO_PRIMARY ) <= 0 )
		{
			ReleaseFireButton();
			return;
		}
	}

	BaseClass::PressFireButton( duration );
}


//-----------------------------------------------------------------------------------------------------
void CTFBot::PressAltFireButton( float duration )
{
	// can't fire if stunned
	// @todo Tom Bui: Eventually, we'll probably want to check the actual weapon for supress fire
	if ( m_Shared.IsControlStunned() || m_Shared.IsLoserStateStunned() || HasAttribute( CTFBot::SUPPRESS_FIRE ) )
	{
		ReleaseAltFireButton();
		return;
	}

	BaseClass::PressAltFireButton( duration );
}


//-----------------------------------------------------------------------------------------------------
void CTFBot::PressSpecialFireButton( float duration )
{
	// can't fire if stunned
	// @todo Tom Bui: Eventually, we'll probably want to check the actual weapon for supress fire
	if ( m_Shared.IsControlStunned() || m_Shared.IsLoserStateStunned() || HasAttribute( CTFBot::SUPPRESS_FIRE ) )
	{
		ReleaseAltFireButton();
		return;
	}

	BaseClass::PressSpecialFireButton( duration );
}


//-----------------------------------------------------------------------------------------------------
class CCountClassMembers
{
public:
	CCountClassMembers( const CTFBot *me, int teamID )
	{
		m_me = me;
		m_myTeam = teamID;
		m_teamSize = 0;
		
		for( int i=0; i<TF_LAST_NORMAL_CLASS; ++i )
			m_count[i] = 0;
	}

	bool operator() ( CBasePlayer *basePlayer )
	{
		CTFPlayer *player = (CTFPlayer *)basePlayer;

		if ( player->GetTeamNumber() != m_myTeam )
			return true;

		++m_teamSize;

		if ( m_me->IsSelf( player ) )
			return true;

		++m_count[ player->GetDesiredPlayerClassIndex() ];

		return true;
	}

	const CTFBot *m_me;
	int m_myTeam;
	int m_count[ TF_LAST_NORMAL_CLASS+1 ];
	int m_teamSize;
};


//-----------------------------------------------------------------------------------------------------
bool CTFBot::GetWeightDesiredClassToSpawn( CUtlVector< ETFClass > &vecClassToSpawn ) const
{
	// make sure there's nothing in the output
	vecClassToSpawn.RemoveAll();

	if ( !CanChangeClass() )
	{
		vecClassToSpawn.AddToTail( (ETFClass)GetPlayerClass()->GetClassIndex() );
		return false;
	}

	struct ClassSelectionInfo
	{
		ETFClass m_class;
		int m_minTeamSizeToSelect;					// team must have this many members to choose this class
		int m_countPerTeamSize;						// must have 1 Medic for each 4 team members, for example
		int m_minLimit;								// minimum that must be present (once other constraints are met)
		int m_maxLimit[NUM_DIFFICULTY_LEVELS];	// maximum that can be present (-1 for infinite)
	};

	const int NoLimit = -1;

	static ClassSelectionInfo defenseRoster[] =
	{
		{ TF_CLASS_ENGINEER,		0, 4, 1, { 1, 2, 3, 3 } },
		{ TF_CLASS_SOLDIER,			0, 0, 0, { NoLimit, NoLimit, NoLimit, NoLimit } },
		{ TF_CLASS_DEMOMAN,			0, 0, 0, { 2, 3, 3, 3 } },
		{ TF_CLASS_PYRO,			3, 0, 0, { NoLimit, NoLimit, NoLimit, NoLimit } },
		{ TF_CLASS_HEAVYWEAPONS,	3, 0, 0, { 1, 1, 2, 2 } },
		{ TF_CLASS_MEDIC,			4, 4, 1, { 1, 1, 2, 2 } },
		{ TF_CLASS_SNIPER,			5, 0, 0, { 0, 1, 1, 1 } },
		{ TF_CLASS_SPY,				5, 0, 0, { 0, 1, 2, 2 } },
		{ TF_CLASS_CIVILIAN,		0, 0, 0, { 1, 1, 2, 2 } },

		{ TF_CLASS_UNDEFINED,		0, -1 },
	};

	static ClassSelectionInfo offenseRoster[] =
	{
		{ TF_CLASS_SCOUT,			0, 0, 1, { 3, 3, 3, 3 } },
		{ TF_CLASS_SOLDIER,			0, 0, 0, { NoLimit, NoLimit, NoLimit, NoLimit } },
		{ TF_CLASS_DEMOMAN,			0, 0, 0, { 2, 3, 3, 3 } },							// must limit demomen, or the whole team will go demo to take out tough sentryguns
		{ TF_CLASS_PYRO,			3, 0, 0, { NoLimit, NoLimit, NoLimit, NoLimit } },
		{ TF_CLASS_HEAVYWEAPONS,	3, 0, 0, { 1, 1, 2, 2 } },
		{ TF_CLASS_MEDIC,			4, 4, 1, { 1, 1, 2, 2 } },
		{ TF_CLASS_SNIPER,			5, 0, 0, { 0, 1, 1, 1 } },
		{ TF_CLASS_SPY,				5, 0, 0, { 0, 1, 2, 2 } },
		{ TF_CLASS_ENGINEER,		5, 0, 0, { 1, 1, 1, 1 } },
		{ TF_CLASS_CIVILIAN,		0, 0, 0, { 1, 1, 2, 2 } },

		{ TF_CLASS_UNDEFINED,		0, -1 },
	};

	static ClassSelectionInfo compRoster[] =
	{
		{ TF_CLASS_SCOUT,			0, 0, 0, { 0, 0, 2, 2 } },
		{ TF_CLASS_SOLDIER,			0, 0, 0, { 0, 0, NoLimit, NoLimit } },
		{ TF_CLASS_DEMOMAN,			0, 0, 0, { 0, 0, 2, 2 } },							// must limit demomen, or the whole team will go demo to take out tough sentryguns
		{ TF_CLASS_PYRO,			0, -1 },
		{ TF_CLASS_HEAVYWEAPONS,	3, 0, 0, { 0, 0, 2, 2 } },
		{ TF_CLASS_MEDIC,			1, 0, 1, { 0, 0, 1, 1 } },
		{ TF_CLASS_SNIPER,			0, -1 },
		{ TF_CLASS_SPY,				0, -1 },
		{ TF_CLASS_ENGINEER,		0, -1 },
		{ TF_CLASS_CIVILIAN,		0, 0, 0, { 1, 1, 2, 2 } },

		{ TF_CLASS_UNDEFINED,		0, -1 },
	};

	// count classes in use by my team, not including me
	CCountClassMembers currentRoster( this, GetTeamNumber() );
	ForEachPlayer( currentRoster );

	// assume offense
	ClassSelectionInfo *desiredRoster = offenseRoster;

	if ( TFGameRules()->IsMatchTypeCompetitive() )
	{
		desiredRoster = compRoster;
	}
	else if ( TFGameRules()->IsInKothMode() )
	{
		CTeamControlPoint *point = GetMyControlPoint();
		if ( point )
		{
			if ( GetTeamNumber() == ObjectiveResource()->GetOwningTeam( point->GetPointIndex() ) )
			{
				// defend our point
				desiredRoster = defenseRoster;
			}
		}
	}
	else if ( TFGameRules()->GetGameType() == TF_GAMETYPE_CP )
	{
		CUtlVector< CTeamControlPoint * > captureVector;
		TFGameRules()->CollectCapturePoints( const_cast< CTFBot * >( this ), &captureVector );

		CUtlVector< CTeamControlPoint * > defendVector;
		TFGameRules()->CollectDefendPoints( const_cast< CTFBot * >( this ), &defendVector );

		// if we have any points we can capture, try to do so
		if ( captureVector.Count() > 0 || defendVector.Count() == 0 )
		{
			desiredRoster = offenseRoster;
		}
		else
		{
			desiredRoster = defenseRoster;
		}
	}
	else if ( TFGameRules()->GetGameType() == TF_GAMETYPE_ESCORT )
	{
		if ( GetTeamNumber() == TF_TEAM_RED )
		{
			desiredRoster = defenseRoster;
		}
	}

	// build vector of classes we can pick from
	CUtlVector< ETFClass > desiredClassVector;
	CUtlVector< ETFClass > allowedClassForBotRosterVector;

	bool bHasRequiredClass = false;
	int nCurrentMinRequiredClass = INT_MAX;
	for ( int i = 0; desiredRoster[i].m_class != TF_CLASS_UNDEFINED; ++i )
	{
		ClassSelectionInfo *desiredClassInfo = &desiredRoster[ i ];

		if ( TFGameRules()->CanBotChooseClass( const_cast< CTFBot * >( this ), desiredClassInfo->m_class ) == false )
		{
			// not allowed to use this class
			continue;
		}
		// just in case we hit the class limits, we want to make sure we select a class that is allowed
		allowedClassForBotRosterVector.AddToTail( desiredClassInfo->m_class );

		if ( currentRoster.m_teamSize < desiredClassInfo->m_minTeamSizeToSelect )
		{
			// team is too small to choose this class
			continue;
		}

		if ( bHasRequiredClass && currentRoster.m_count[ desiredClassInfo->m_class ] > nCurrentMinRequiredClass )
		{
			// looking for required class, anything over the min count should be ignored
			continue;
		}

		// check limits
		if ( currentRoster.m_count[ desiredClassInfo->m_class ] < desiredClassInfo->m_minLimit )
		{
			// below required limit - choose only this class
			if ( currentRoster.m_count[ desiredClassInfo->m_class ] < nCurrentMinRequiredClass )
			{
				nCurrentMinRequiredClass = currentRoster.m_count[ desiredClassInfo->m_class ];
				desiredClassVector.RemoveAll();
			}
			desiredClassVector.AddToTail( desiredClassInfo->m_class );

			bHasRequiredClass = true;
			continue;
		}

		int maxLimit = desiredClassInfo->m_maxLimit[ (int)clamp( GetDifficulty(), CTFBot::EASY, CTFBot::EXPERT ) ];
		if ( maxLimit > NoLimit && currentRoster.m_count[ desiredClassInfo->m_class ] >= maxLimit )
		{
			// at or above limit for this class
			continue;
		}

		if ( desiredClassInfo->m_countPerTeamSize > 0 )
		{
			// how many of this class should there be at the given "per" count
			int maxCountPer = currentRoster.m_teamSize / desiredClassInfo->m_countPerTeamSize;
			if ( currentRoster.m_count[ desiredClassInfo->m_class ] - desiredClassInfo->m_minTeamSizeToSelect < maxCountPer )
			{
				// below required limit - choose only this class
				if ( currentRoster.m_count[ desiredClassInfo->m_class ] < nCurrentMinRequiredClass )
				{
					nCurrentMinRequiredClass = currentRoster.m_count[ desiredClassInfo->m_class ];
					desiredClassVector.RemoveAll();
				}
				desiredClassVector.AddToTail( desiredClassInfo->m_class );
				
				bHasRequiredClass = true;
				continue;
			}
		}

		// valid class to choose
		if ( !bHasRequiredClass )
		{
			desiredClassVector.AddToTail( desiredClassInfo->m_class );
		}
	}

	// copy to output
	if ( desiredClassVector.Count() == 0 )
	{
		vecClassToSpawn = allowedClassForBotRosterVector;
	}
	else
	{
		vecClassToSpawn = desiredClassVector;
	}

	return bHasRequiredClass;
}


//-----------------------------------------------------------------------------------------------------
ETFClass CTFBot::GetPresetClassToSpawn() const
{
	if ( !CanChangeClass() )
	{
		return (ETFClass)GetPlayerClass()->GetClassIndex();
	}

	static ETFClass offenseRoster[] =
	{
		TF_CLASS_MEDIC,
		TF_CLASS_ENGINEER,
		TF_CLASS_SOLDIER,
        TF_CLASS_CIVILIAN,
		TF_CLASS_HEAVYWEAPONS,
		TF_CLASS_DEMOMAN,
		TF_CLASS_SCOUT,

		TF_CLASS_PYRO,
		TF_CLASS_SOLDIER,
		TF_CLASS_DEMOMAN,
		TF_CLASS_SNIPER,
		TF_CLASS_MEDIC,
		TF_CLASS_CIVILIAN,
		TF_CLASS_SPY,
	};

	static ETFClass defenseRoster[] =
	{
		TF_CLASS_MEDIC,
		TF_CLASS_ENGINEER,
		TF_CLASS_SOLDIER,
		TF_CLASS_CIVILIAN,
		TF_CLASS_DEMOMAN,
		TF_CLASS_SCOUT,
		TF_CLASS_HEAVYWEAPONS,

		TF_CLASS_SNIPER,
		TF_CLASS_ENGINEER,
		TF_CLASS_SOLDIER,
		TF_CLASS_MEDIC,
		TF_CLASS_CIVILIAN,
		TF_CLASS_PYRO,
		TF_CLASS_SPY,
	};

	static ETFClass compRoster[] =
	{
		TF_CLASS_MEDIC,
		TF_CLASS_SCOUT,
		TF_CLASS_SOLDIER,
		TF_CLASS_CIVILIAN,
		TF_CLASS_DEMOMAN,
		TF_CLASS_SCOUT,
		TF_CLASS_SOLDIER,

		TF_CLASS_HEAVYWEAPONS,
		TF_CLASS_PYRO,
		TF_CLASS_MEDIC,
		TF_CLASS_CIVILIAN,
		TF_CLASS_ENGINEER,
		TF_CLASS_SNIPER,
		TF_CLASS_SPY,
	};

	// make sure we have completed list of rolls per team
	COMPILE_TIME_ASSERT( ARRAYSIZE( offenseRoster ) == 14 );
	COMPILE_TIME_ASSERT( ARRAYSIZE( defenseRoster ) == 14 );
	COMPILE_TIME_ASSERT( ARRAYSIZE( compRoster ) == 14 );

	// assume offense
	ETFClass *desiredRoster = offenseRoster;

	if ( TFGameRules()->IsMatchTypeCompetitive() )
	{
		desiredRoster = compRoster;
	}
	else if ( TFGameRules()->IsInKothMode() )
	{
		CTeamControlPoint *point = GetMyControlPoint();
		if ( point )
		{
			if ( GetTeamNumber() == ObjectiveResource()->GetOwningTeam( point->GetPointIndex() ) )
			{
				// defend our point
				desiredRoster = defenseRoster;
			}
		}
	}
	else if ( TFGameRules()->GetGameType() == TF_GAMETYPE_CP )
	{
		CUtlVector< CTeamControlPoint * > captureVector;
		TFGameRules()->CollectCapturePoints( const_cast< CTFBot * >( this ), &captureVector );

		CUtlVector< CTeamControlPoint * > defendVector;
		TFGameRules()->CollectDefendPoints( const_cast< CTFBot * >( this ), &defendVector );

		// if we have any points we can capture, try to do so
		if ( captureVector.Count() > 0 || defendVector.Count() == 0 )
		{
			desiredRoster = offenseRoster;
		}
		else
		{
			desiredRoster = defenseRoster;
		}
	}
	else if ( TFGameRules()->GetGameType() == TF_GAMETYPE_ESCORT )
	{
		if ( GetTeamNumber() == TF_TEAM_RED )
		{
			desiredRoster = defenseRoster;
		}
	}

	// count classes in use by my team, not including me
	CCountClassMembers currentRoster( this, GetTeamNumber() );
	ForEachPlayer( currentRoster );

	int classCount[TF_LAST_NORMAL_CLASS];
	V_memset( classCount, 0, sizeof( classCount ) );
	for ( int i=0; i<14; ++i )
	{
		ETFClass iClass = desiredRoster[i];

		if ( currentRoster.m_count[ iClass ] > classCount[ iClass ] )
		{
			// if we have enough of this class, skip it
			classCount[ iClass ]++;
		}
		else
		{
			return iClass;
		}
	}

    CUtlVector< ETFClass > desiredClassVector;
    GetWeightDesiredClassToSpawn( desiredClassVector );

    if ( desiredClassVector.Count() > 0 )
    {
        ETFClass current = (ETFClass)GetPlayerClass()->GetClassIndex();
        int idx = desiredClassVector.Find( current );
        if ( idx >= 0 )
            return current;                       // stay on current class if legal

        return desiredClassVector[ RandomInt( 0, desiredClassVector.Count() - 1 ) ];
    }

    // First fallback: Prefer current class.
    ETFClass current = (ETFClass)GetPlayerClass()->GetClassIndex();
    if ( current >= TF_FIRST_NORMAL_CLASS && current < TF_LAST_NORMAL_CLASS )
        return current;

	// ABSOLUTE FALLBACK: If all else fails, and every class we could play is unavailable, just choose a random class, so we don't get stuck in limbo.
    return (ETFClass)RandomInt( TF_FIRST_NORMAL_CLASS, TF_LAST_NORMAL_CLASS - 1 );
}


bool CTFBot::CanChangeClass() const
{
	// if we are an engineer with an active sentry or teleporters, don't switch
	if ( IsPlayerClass( TF_CLASS_ENGINEER ) )
	{
		if ( const_cast< CTFBot * >( this )->GetObjectOfType( OBJ_SENTRYGUN ) ||
			const_cast< CTFBot * >( this )->GetObjectOfType( OBJ_TELEPORTER, MODE_TELEPORTER_EXIT ) )
		{
			return false;
		}
	}
	// if a medic has 25% uber charge or more, don't allow to change class
	else if ( IsPlayerClass( TF_CLASS_MEDIC ) )
	{
		CWeaponMedigun *medigun = dynamic_cast< CWeaponMedigun * >( m_Shared.GetActiveTFWeapon() );
		if ( medigun && medigun->GetChargeLevel() > 0.25f )
		{
			return false;
		}
	}

	return true;
}


//-----------------------------------------------------------------------------------------------------
/**
 * NOTE: Assumes bot's difficulty has been set, and the bot is on a team.
 */
const char *CTFBot::GetNextSpawnClassname( void ) const
{
	ETFClass iNextClass = TF_CLASS_UNDEFINED;

	const char *pszForceClass = tf_bot_force_class.GetString();
	if ( !FStrEq( pszForceClass, "" ) )
	{
		iNextClass = (ETFClass)GetClassIndexFromString( pszForceClass );
	}

	if ( iNextClass == TF_CLASS_UNDEFINED && tf_bot_spawn_use_preset_roster.GetBool() && ( !TFGameRules() || !TFGameRules()->IsInTraining() ))
	{
		iNextClass = GetPresetClassToSpawn();
	}
	else if ( iNextClass == TF_CLASS_UNDEFINED )
	{
		CUtlVector< ETFClass > desiredClassVector;
		GetWeightDesiredClassToSpawn( desiredClassVector );
		if ( desiredClassVector.Count() == 0 )
		{
			// nothing available
			Warning( "TFBot unable to choose a class, defaulting to 'auto'\n" );
			return "auto";
		}

		int which = RandomInt( 0, desiredClassVector.Count() - 1 );

        ETFClass currentClass = (ETFClass)GetPlayerClass()->GetClassIndex();
        int curIdx = desiredClassVector.Find( currentClass );
        if ( curIdx >= 0 )
        {
            which = curIdx;
        }
        else
        {
            which = RandomInt( 0, desiredClassVector.Count() - 1 );
        }

		// if we need to destroy a sentry, pick a class that can do so
		if ( GetEnemySentry() )
		{
			// best sentry demolitions
			int demoman = desiredClassVector.Find( TF_CLASS_DEMOMAN );
			if ( demoman >= 0 )
			{
				which = demoman;
			}
			else
			{
				// next best sentry demolitions
				int spy = desiredClassVector.Find( TF_CLASS_SPY );
				if ( spy >= 0 )
				{
					which = spy;
				}
				else
				{
					// good sentry demolitions
					int soldier = desiredClassVector.Find( TF_CLASS_SOLDIER );
					if ( soldier >= 0 )
					{
						which = soldier;
					}
				}
			}
		}

		iNextClass = desiredClassVector[ which ];
	}

	Assert( iNextClass != TF_CLASS_UNDEFINED );
	TFPlayerClassData_t *classData = GetPlayerClassData( iNextClass );
	if ( classData )
	{
		return classData->m_szClassName;
	}

	Warning( "TFBot unable to get data for desired class, defaulting to 'auto'\n" );
	return "auto";
}


//-----------------------------------------------------------------------------------------------------
CTFBot::CTFBot()
{
	m_body = new CTFBotBody( this );
	m_locomotor = new CTFBotLocomotion( this );
	m_vision = new CTFBotVision( this );
	ALLOCATE_INTENTION_INTERFACE( CTFBot );
	iOldClassIndex = 0;

	m_dynaGoal = vec3_origin;
	m_costRouteType = m_dynaRouteType = DEFAULT_ROUTE;
	m_isFollowingDynamesh = m_didAskDynamesh = m_isGoingForAir = m_isDynameshLow = m_isNearDynameshGap = m_canNavReachGoal = false;
	m_deathSpotTimer.Invalidate();

	m_spawnArea = NULL;
	m_weaponRestrictionFlags = 0;
	m_attributeFlags = 0;
	m_homeArea = NULL;
	m_squad = NULL;
	m_didReselectClass = false;
	m_enemySentry = NULL;
	m_spotWhereEnemySentryLastInjuredMe = vec3_origin;
	m_lastEngineerBuildSpot = vec3_origin;
	m_engineerNestObjective = vec3_origin;
	m_engineerNestSpot = vec3_origin;
	m_isLookingAroundForEnemies = true;
	m_behaviorFlags = 0;
	m_attentionFocusEntity = NULL;
	m_noisyTimer.Invalidate();

	if ( TFGameRules()->IsInTraining() )
	{
		m_difficulty = CTFBot::EASY;
	}
	else
	{
		m_difficulty = clamp( (CTFBot::DifficultyType)tf_bot_difficulty.GetInt(), CTFBot::EASY, CTFBot::EXPERT );
	}

	m_actionPoint = NULL;
	m_proxy = NULL;
	m_spawner = NULL;

	m_myControlPoint = NULL;

	SetMission( NO_MISSION, MISSION_DOESNT_RESET_BEHAVIOR_SYSTEM );
	SetMissionTarget( NULL );
	m_missionString.Clear();

	m_fModelScaleOverride = -1.0f;
	m_maxVisionRangeOverride = -1.0f;
	m_squadFormationError = 0.0f;

	m_hFollowingFlagTarget = NULL;

	SetShouldQuickBuild( false );
	SetAutoJump( 0.f, 0.f );

	ClearSniperSpots();

	m_bIsAggressiveFromBuff = false;
	m_weaponCommitTimer.Invalidate();

	m_flAnger = 0.0f;
	m_flCockiness = 0.0f;
	m_flLastEmotionThink = 0.0f;
	m_bIsRageQuitting = false;
	m_nConsecutiveDeathsFromLastKiller = 0;
	m_iDamageCustom = 0;
	m_bIsBlastJumping = false;
	m_bCombatStrafing = false;
	m_combatStrafeDir = 0;

	ListenForGameEvent( "teamplay_point_startcapture" );
	ListenForGameEvent( "teamplay_point_captured" );
	ListenForGameEvent( "teamplay_round_win" );
	ListenForGameEvent( "teamplay_flag_event" );
	ListenForGameEvent( "player_death" );
}


//-----------------------------------------------------------------------------------------------------
CTFBot::~CTFBot()
{
	// delete Intention first, since destruction of Actions may access other components
	DEALLOCATE_INTENTION_INTERFACE;

	if ( m_body )
		delete m_body;

	if ( m_locomotor )
		delete m_locomotor;

	if ( m_vision )
		delete m_vision;

	m_suspectedSpyVector.PurgeAndDeleteElements();
}


//-----------------------------------------------------------------------------------------------------
void CTFBot::Spawn()
{
	BaseClass::Spawn();

	m_dynaRoute.Clear();
	m_isFollowingDynamesh = false;
	m_isSwimming = false;

	if ( GetObjectCount() == 0 )
	{
		m_engineerNestObjective = vec3_origin;
		m_engineerNestSpot = vec3_origin;
	}

	int newClass = GetPlayerClass()->GetClassIndex();

	if (newClass != iOldClassIndex && !tf_bot_keep_class_after_death.GetBool())
	{
		ResetLoadout();
	}

	m_InitialLoadoutLoadTimer.Start(RandomFloat(TFBOT_MIN_LOADOUT_WAIT, TFBOT_MAX_LOADOUT_WAIT));

	m_spawnArea = NULL;
	m_justLostPointTimer.Invalidate();
	m_squad = NULL;
	m_didReselectClass = false;
	m_isLookingAroundForEnemies = true;
	m_attentionFocusEntity = NULL;

	m_suspectedSpyVector.PurgeAndDeleteElements();
	m_knownSpyVector.RemoveAll();
	m_delayedNoticeVector.RemoveAll();

	m_myControlPoint = NULL;
	ClearSniperSpots();
	ClearTags();

	m_hFollowingFlagTarget = NULL;

	m_requiredWeaponStack.Clear();
	SetShouldQuickBuild( false );

	m_bIsAggressiveFromBuff = false;
	m_weaponCommitTimer.Invalidate();

	SetSquadFormationError( 0.0f );
	SetBrokenFormation( false );

	GetVisionInterface()->ForgetAllKnownEntities();

	m_bIsBlastJumping = false;
	m_usedBlastJumpOrigins.RemoveAll();
	m_ignoreMedicTimer.Invalidate();
	m_ignoreCivilianTimer.Invalidate();
	m_ignoreAmmoTimer.Invalidate();
	m_ignoreHealthTimer.Invalidate();

    m_flAnger = ( RandomFloat( 0.0f, 1.0f ) < 0.20f )
        ? RandomFloat( 0.10f, 0.50f )
        : 0.0f;
    m_flCockiness = ( RandomFloat( 0.0f, 1.0f ) < 0.20f )
        ? RandomFloat( 0.10f, 0.90f )
        : 0.0f;
    m_insultTimer.Invalidate();
    m_highAngerTimer.Invalidate();
    m_flLastEmotionThink = 0.0f;
    m_bIsRageQuitting = false;
    m_rageQuitDelayTimer.Invalidate();
}


//-----------------------------------------------------------------------------------------------------
void CTFBot::SetMission( MissionType mission, bool resetBehaviorSystem )
{
	SetPrevMission( m_mission );
	m_mission = mission;

	if ( resetBehaviorSystem )
	{
		// reset the behavior system to start the given mission
		GetIntentionInterface()->Reset();
	}

	// Temp hack - some missions play an idle loop
	if ( m_mission > NO_MISSION )
	{
		StartIdleSound();
	}
}

//-----------------------------------------------------------------------------------------------------
bool CTFBot::ShouldReEvaluateCurrentClass( void ) const
{
	ETFClass iCurrentClass = ( ETFClass )GetPlayerClass()->GetClassIndex();
	Assert( iCurrentClass != TF_CLASS_UNDEFINED );
	TFPlayerClassData_t *classData = GetPlayerClassData( iCurrentClass );
	Assert( classData );
	return classData && !FStrEq( classData->m_szClassName, GetNextSpawnClassname() );
}

// UGLY HACK TO FIX BOTS NOT RE-EVALUATING THEIR CLASS WHEN THEY SWITCH TEAM
// NEED TO REVISIT THIS AND UNDERSTAND THE COMMENT BELOW ABOUT DOING IT OUTSIDE THE BEHAVIOR SYSTEM
//-----------------------------------------------------------------------------------------------------
void CTFBot::ReEvaluateCurrentClass( void )
{
	// having the bot die will trigger them to
	// re-evaluate their class in PhysicsSimulate() below
	CommitSuicide( false, true );
}

//-----------------------------------------------------------------------------------------------------
void CTFBot::PhysicsSimulate( void )
{
	if ( m_isFollowingDynamesh && ( !IsAlive() || !SteerByDynamesh() ) )
	{
		StopFollowingDynamesh();
	}
	KeepAfloat();

	BaseClass::PhysicsSimulate();

	UpdateEmotions();

    UpdateBlastJumpSpotGeneration();

    if ( tf_bot_debug_blastjump_spots.GetBool() )
	    DrawBlastJumpSpots();

	UpdateEngineerBuildSpotGeneration();

	if ( tf_bot_debug_engineer_build_spots.GetBool() )
		DrawEngineerBuildSpots();

    if ( IsAlive() )
	{
		UpdateDoubleJump(); // Only used by Scouts
		UpdateCombatMovement();

		// We have an offensive buff or a nearby teammate does
		// Become aggresive
		const bool bIsBuffed = HasOffensiveBuff() || HasNearbyBuffedTeammate();
		if ( bIsBuffed && !HasAttribute( CTFBot::AGGRESSIVE ) )
		{
			SetAttribute( CTFBot::AGGRESSIVE );
			m_bIsAggressiveFromBuff = true;
		}
		else if ( !bIsBuffed && m_bIsAggressiveFromBuff )
		{
			ClearAttribute( CTFBot::AGGRESSIVE );
			m_bIsAggressiveFromBuff = false;
		}

		if ( m_InitialLoadoutLoadTimer.HasStarted() && m_InitialLoadoutLoadTimer.IsElapsed() )
		{
			HandleLoadout();
		}
	}

	if ( m_spawnArea == NULL )
	{
		m_spawnArea = GetLastKnownArea();
	}

	if ( HasAttribute( CTFBot::ALWAYS_CRIT ) && !m_Shared.InCond( TF_COND_CRITBOOSTED_USER_BUFF ) )
	{
		m_Shared.AddCond( TF_COND_CRITBOOSTED_USER_BUFF );
	}

	// force my speed to be recalculated to keep squad together and restore speed afterwards
	TeamFortress_SetSpeed();

	if ( IsInASquad() )
	{
		if ( GetSquad()->GetMemberCount() <= 1 || GetSquad()->GetLeader() == NULL )
		{
			// squad has collapsed - disband it
			LeaveSquad();
		}
	}


	// If we're dead, choose a new class.
	// We need to do this outside of the behavior system, since changing class can
	// sometimes force an immediate respawn, which will destroy the bot's existing actions out from under it.
	if ( !IsAlive() && !m_didReselectClass && tf_bot_keep_class_after_death.GetBool() == false && TFGameRules()->CanBotChangeClass( this ) )
	{
		if ( TFGameRules() && ( TFGameRules()->IsMannVsMachineMode() && GetTeamNumber() == TF_TEAM_PVE_INVADERS ) )
			return;

		HandleCommand_JoinClass( GetNextSpawnClassname() );

		m_didReselectClass = true;
	}
}


//-----------------------------------------------------------------------------------------------------
bool CTFBot::IsOnObjective() const
{
	if ( const_cast<CTFBot*>( this )->IsCapturingPoint() )
		return true;

	if ( const_cast<CTFBot*>( this )->GetControlPointStandingOn() )
		return true;

	if ( const_cast<CTFBot*>( this )->GetCaptureZoneStandingOn() )
		return true;

	if ( TFGameRules()->GetGameType() == TF_GAMETYPE_ESCORT )
	{
		CBaseEntity *pTrain = gEntList.FindEntityByClassname( NULL, "func_tracktrain" );
		while ( pTrain )
		{
			if ( IsRangeLessThan( pTrain, 200.0f ) )
				return true;
			pTrain = gEntList.FindEntityByClassname( pTrain, "func_tracktrain" );
		}
	}

	return false;
}

//-----------------------------------------------------------------------------------------------------
bool CTFBot::HasOffensiveBuff( void ) const
{
	if ( m_Shared.InCond( TF_COND_INVULNERABLE ) ||
		 m_Shared.InCond( TF_COND_INVULNERABLE_WEARINGOFF ) ||
		 m_Shared.InCond( TF_COND_CRITBOOSTED ) ||
		 m_Shared.InCond( TF_COND_CRITBOOSTED_USER_BUFF ) ||
		 m_Shared.InCond( TF2M_COND_BOOST_MINICRITS ) ||
		 m_Shared.InCond( TF2M_COND_BOOST_REFLECT ) )
	{
		return true;
	}

	if ( m_Shared.InCond( TF2M_COND_DEFENSEBUFF_CIVILIAN ) )
		return true;

	for ( int i = 0; i < m_Shared.GetNumHealers(); ++i )
	{
		if ( !m_Shared.HealerIsDispenser( i ) )
			return true;
	}

	return false;
}

//-----------------------------------------------------------------------------------------------------
bool CTFBot::HasNearbyBuffedTeammate( float flRange ) const
{
	CUtlVector< CTFPlayer * > teammates;
	CollectPlayers( &teammates, GetTeamNumber(), COLLECT_ONLY_LIVING_PLAYERS );

	const float flRangeSqr = flRange * flRange;

	for ( int i = 0; i < teammates.Count(); ++i )
	{
		CTFPlayer *pTeammate = teammates[i];
		if ( pTeammate == this )
			continue;

		if ( ( pTeammate->GetAbsOrigin() - GetAbsOrigin() ).LengthSqr() > flRangeSqr )
			continue;

		if ( pTeammate->m_Shared.InCond( TF_COND_INVULNERABLE ) ||
			 pTeammate->m_Shared.InCond( TF_COND_INVULNERABLE_WEARINGOFF ) ||
			 pTeammate->m_Shared.InCond( TF_COND_CRITBOOSTED ) ||
			 pTeammate->m_Shared.InCond( TF_COND_CRITBOOSTED_USER_BUFF ) ||
			 pTeammate->m_Shared.InCond( TF2M_COND_BOOST_MINICRITS ) ||
			 pTeammate->m_Shared.InCond( TF2M_COND_BOOST_REFLECT ) )
		{
			return true;
		}
	}

	return false;
}

//-----------------------------------------------------------------------------------------------------
bool CTFBot::IsAdvantageousEngagement( const CKnownEntity *threat ) const
{
	if ( !threat || !threat->GetEntity() )
		return false;

	// We're robots. We don't give a fuck.
	if ( TFGameRules()->IsMannVsMachineMode() && GetTeamNumber() == TF_TEAM_PVE_INVADERS )
		return true;

	// We have some kind of offensive buff (uber, civilian boost), we should push up.
    if ( HasOffensiveBuff() )
		return true;

	// If a nearby teammate is buffed, we should probably push with them.
	if ( HasNearbyBuffedTeammate() )
		return true;

	// If we're on an objective, we should fight to defend it.
    if ( IsOnObjective() )
		return true;
	
	// Our threat is ubercharged. RETREAT.
	CBaseEntity *ent = threat->GetEntity();
	CTFPlayer *pEnemy = ToTFPlayer( ent );
	if ( pEnemy && pEnemy->IsAlive() )
	{
		if ( pEnemy->m_Shared.IsInvulnerable() ||
			 pEnemy->m_Shared.InCond( TF_COND_INVULNERABLE ) ||
			 pEnemy->m_Shared.InCond( TF_COND_INVULNERABLE_WEARINGOFF ) )
		{
			return false;
		}
	}

	// We should not engage sentry guns that are too far away, unless we have a good reason to.
	if ( ent->IsBaseObject() )
	{
		CBaseObject *obj = static_cast<CBaseObject*>( ent );
		if ( obj->GetType() == OBJ_SENTRYGUN )
		{
			const float SentryEngageRange = 400.0f;
			if ( IsRangeGreaterThan( obj->GetAbsOrigin(), SentryEngageRange ) )
				return false;
		}

	}

	CTFPlayer *enemy = ToTFPlayer( ent );
	if ( !enemy )
		return true;

	const bool theyAreLookingAtMe = IsThreatAimingTowardMe( enemy, 0.7f );
	const bool theyAreFiringAtMe  = IsThreatFiringAtMe( enemy );

	bool theyHaveNoticedMe = theyAreLookingAtMe || theyAreFiringAtMe;

	if ( !theyHaveNoticedMe )
		return true;

	// Compare our health to the enemy...
	float myHealthFrac    = (float)GetHealth() / (float)GetMaxHealth();
	float theirHealthFrac = (float)enemy->GetHealth() / (float)enemy->GetMaxHealth();

	// We should not fight the enemy if we are at a significant health disadvantage (we have less than 40% health and they have at least 15% more health than us).
	if ( myHealthFrac < 0.40f && theirHealthFrac > myHealthFrac + 0.15f )
		return false;

	int myClass    = GetPlayerClass()->GetClassIndex();
	int theirClass = enemy->GetPlayerClass()->GetClassIndex();

	if ( myClass == TF_CLASS_SCOUT )
	{
		if ( theirClass == TF_CLASS_HEAVYWEAPONS ||
			 theirClass == TF_CLASS_SOLDIER ||
			 theirClass == TF_CLASS_DEMOMAN )
		{
			if ( theirHealthFrac > 0.5f && myHealthFrac < 0.7f )
			{
				const float safeRange = 800.0f;
				if ( IsRangeLessThan( enemy, safeRange ) )
					return false;
			}
		}
	}

	// If we are these classes, we should not engage a Heavy at close range if the Heavy has more than 40% health.
	if ( myClass == TF_CLASS_ENGINEER || myClass == TF_CLASS_MEDIC || myClass == TF_CLASS_SPY || myClass == TF_CLASS_SNIPER )
	{
		if ( theirClass == TF_CLASS_HEAVYWEAPONS )
		{
			const float HeavyEngageRange = 500.0f;
			if ( IsRangeLessThan( enemy, HeavyEngageRange ) && theirHealthFrac > 0.4f )
				return false;
		}
	}

	return true;
}


//-----------------------------------------------------------------------------------------------------
static bool IsInOwnSpawnRoom( CBaseCombatCharacter *who )
{
	CTFNavArea *area = (CTFNavArea *)who->GetLastKnownArea();
	return area && area->HasAttributeTF( who->GetTeamNumber() == TF_TEAM_RED ? TF_NAV_SPAWN_ROOM_RED : TF_NAV_SPAWN_ROOM_BLUE );
}


//-----------------------------------------------------------------------------------------------------
bool CTFBot::IsWaitingForSetup( const CKnownEntity *threat ) const
{
	if ( !TFGameRules()->InSetup() )
		return false;

	if ( IsInOwnSpawnRoom( const_cast< CTFBot * >( this ) ) )
		return true;

	CBaseCombatCharacter *enemy = ( threat && threat->GetEntity() ) ? threat->GetEntity()->MyCombatCharacterPointer() : NULL;
	return enemy && IsInOwnSpawnRoom( enemy );
}


//-----------------------------------------------------------------------------------------------------
void CTFBot::StartCombatStrafe()
{
	// Pick a random direction
	Vector vecRight;
	AngleVectors( EyeAngles(), NULL, &vecRight, NULL );

	trace_t trLeft, trRight;
	UTIL_TraceLine( WorldSpaceCenter(), WorldSpaceCenter() - vecRight * 100.0f,
					MASK_SOLID_BRUSHONLY, this, COLLISION_GROUP_NONE, &trLeft );
	UTIL_TraceLine( WorldSpaceCenter(), WorldSpaceCenter() + vecRight * 100.0f,
					MASK_SOLID_BRUSHONLY, this, COLLISION_GROUP_NONE, &trRight );

	const ILocomotion *mover = GetLocomotionInterface();
	const bool bUseMesh = UsesDynamesh() && Dynamesh_IsComplete() && mover->IsOnGround();
	vecRight.z = 0.0f;
	const bool bLeftOpen = trLeft.fraction >= 0.5f && ( bUseMesh ? Dynamesh_CanWalkStraight( GetAbsOrigin(), GetAbsOrigin() - vecRight * 80.0f ) : !mover->HasPotentialGap( GetAbsOrigin(), GetAbsOrigin() - vecRight * 100.0f ) );
	const bool bRightOpen = trRight.fraction >= 0.5f && ( bUseMesh ? Dynamesh_CanWalkStraight( GetAbsOrigin(), GetAbsOrigin() + vecRight * 80.0f ) : !mover->HasPotentialGap( GetAbsOrigin(), GetAbsOrigin() + vecRight * 100.0f ) );

	m_combatStrafeCooldownTimer.Start( RandomFloat( 0.35f, 0.80f ) );

	int dir = 0;
	if ( bLeftOpen && bRightOpen )
		dir = ( RandomInt( 0, 1 ) == 0 ) ? -1 : +1;
	else if ( bRightOpen )
		dir = +1;
	else if ( bLeftOpen )
		dir = -1;
	else
		return;

	m_combatStrafeDir = dir;
	m_bCombatStrafing = true;

	m_combatStrafeTimer.Start( RandomFloat( 0.25f, 0.55f ) );
}


//-----------------------------------------------------------------------------------------------------
void CTFBot::DoCombatJump()
{
	if ( GetGroundEntity() == NULL || IsNearDynameshGap() )
		return;

	PressJumpButton( 0.1f );

	// Short cooldown before trying again
	m_combatJumpTimer.Start( RandomFloat( 0.8f, 1.6f ) );
}


//-----------------------------------------------------------------------------------------------------
void CTFBot::UpdateCombatMovement()
{
	bool bMVM = ( TFGameRules() && TFGameRules()->IsMannVsMachineMode() && ( GetTeamNumber() == TF_TEAM_PVE_INVADERS && HasTheFlag() ) ) || ( IsPlayerClass( TF_CLASS_SCOUT ) && IsMiniBoss() );
	bool bIsBadTime = PointInRespawnRoom( this, WorldSpaceCenter() ) || m_bIsBlastJumping;

	bIsBadTime = bIsBadTime || HasAttribute( CTFBot::DISABLE_DODGE ) || m_Shared.IsStealthed() || m_Shared.InCond( TF_COND_DISGUISED ) || m_Shared.InCond( TF_COND_DISGUISING );

	CTFWeaponBase *pWeapon = GetActiveTFWeapon();
	bIsBadTime = bIsBadTime || ( IsPlayerClass( TF_CLASS_ENGINEER ) && ( !pWeapon || pWeapon->IsMeleeWeapon() || !IsCombatWeapon( pWeapon ) ) );

	// We shouldn't be combat strafing or jumping in these situations
	const CKnownEntity *threat = GetVisionInterface()->GetPrimaryKnownThreat( true );
	if ( ( !threat || !threat->IsVisibleRecently() ) || // No Threat
		( bMVM || // MVM Bomb Carrier or Giant Scout
		bIsBadTime ) ) // In Respawnroom or Blast Jumping
	{
		// Stop combat strafing
		if ( m_bCombatStrafing )
		{
			ReleaseLeftButton();
			ReleaseRightButton();
			m_bCombatStrafing = false;
			m_combatStrafeDir = 0;
		}
		return;
	}

	// We shouldn't combat strafe or jump if we're stunned, taunting, or zoomed in.
	if ( m_Shared.IsControlStunned() ||
		 m_Shared.InCond( TF_COND_TAUNTING ) ||
		 m_Shared.InCond( TF_COND_STUNNED ) ||
		 m_Shared.InCond( TF_COND_ZOOMED ) )
	{
		ReleaseLeftButton();
		ReleaseRightButton();
		return;
	}

	// We should strafe in combat
	if ( m_bCombatStrafing )
	{
		if ( m_combatStrafeTimer.IsElapsed() )
		{
			// Strafe finished
			ReleaseLeftButton();
			ReleaseRightButton();
			m_bCombatStrafing = false;
			m_combatStrafeDir = 0;
		}
		else
		{
			// Keep pressing the current strafe direction
			if ( m_combatStrafeDir < 0 )
			{
				PressLeftButton();
				ReleaseRightButton();
			}
			else
			{
				PressRightButton();
				ReleaseLeftButton();
			}
		}
	}
	// Check if we should start a new strafe burst
	else if ( m_combatStrafeCooldownTimer.IsElapsed() )
	{
		if ( TransientlyConsistentRandomValue( 1.5f ) < 0.65f )	// 65% chance
		{
			StartCombatStrafe();
		}
		else
		{
			// Short cooldown before trying again
			m_combatStrafeCooldownTimer.Start( RandomFloat( 0.2f, 0.5f ) );
		}
	}

	// We should jump in combat
	if ( m_combatJumpTimer.IsElapsed() && GetGroundEntity() != NULL )
	{
		if ( TransientlyConsistentRandomValue( 2.0f, 17 ) < 0.22f )	// 22% chance
		{
			if ( !bMVM && !bIsBadTime )
			{
			    DoCombatJump();
			}
		}
		else
		{
			// Short cooldown before trying again
			m_combatJumpTimer.Start( RandomFloat( 0.3f, 0.7f ) );
		}
	}
}


//-----------------------------------------------------------------------------------------------------
void CTFBot::PressDoubleJump( int direction )
{
	if ( IsNearDynameshGap() )
		return;

	PressJumpButton( 0.1f );

	if ( direction < 0 )
	{
		PressLeftButton( 0.25f );
		ReleaseRightButton();
	}
	else
	{
		PressRightButton( 0.25f );
		ReleaseLeftButton();
	}
}


//-----------------------------------------------------------------------------------------------------
bool CTFBot::TryStartDoubleJump()
{
	if ( !IsPlayerClass( TF_CLASS_SCOUT ) )
		return false;

	if ( !IsAlive() || GetGroundEntity() == NULL )
		return false;

	if ( m_bDoubleJumpPending )
		return false;

	// Mostly try to predict projectiles
	Vector vecEye = EyePosition();
	Vector vecForward, vecRight, vecUp;
	AngleVectors( EyeAngles(), &vecForward, &vecRight, &vecUp );

	Vector vecCenter = vecEye + vecForward * 256.0f;
	Vector vecSize( 200, 200, 100 );

	const int maxCollectedEntities = 64;
	CBaseEntity *pObjects[ maxCollectedEntities ];
	int count = UTIL_EntitiesInBox( pObjects, maxCollectedEntities,
									vecCenter - vecSize, vecCenter + vecSize,
									FL_CLIENT | FL_GRENADE );

	bool bIncomingProjectile = false;
	Vector projectileVel;

	for ( int i = 0; i < count; ++i )
	{
		CBaseEntity *pObject = pObjects[i];
		if ( !pObject || pObject == this )
			continue;

		if ( pObject->GetTeamNumber() == GetTeamNumber() )
			continue;

		if ( !FClassnameIs( pObject, "tf_projectile_rocket" ) &&
			 !FClassnameIs( pObject, "tf_projectile_pipe" ) &&
			 !FClassnameIs( pObject, "tf_projectile_pipe_remote" ) &&
			 !FClassnameIs( pObject, "tf_projectile_arrow" ) &&
			 !FClassnameIs( pObject, "tf_projectile_energy_ball" ) &&
			 !FClassnameIs( pObject, "tf_projectile_flare" ) )
		{
			continue;
		}

		// Is it heading roughly toward us?
		Vector toMe = WorldSpaceCenter() - pObject->WorldSpaceCenter();
		float dist = toMe.Length();
		if ( dist > 500.0f )
			continue;

		Vector vel = pObject->GetAbsVelocity();
		if ( vel.LengthSqr() < 1.0f )
			continue;

		vel.NormalizeInPlace();
		toMe.NormalizeInPlace();

		if ( DotProduct( vel, toMe ) > 0.6f )	// Coming toward us
		{
			bIncomingProjectile = true;
			projectileVel = pObject->GetAbsVelocity();
			break;
		}
	}

	// Randomly double-jump in combat, with or without a projectile incoming.
	bool bRandomDoubleJump = false;
	if ( !bIncomingProjectile && GetVisionInterface()->GetPrimaryKnownThreat( true ) )
	{
		if ( TransientlyConsistentRandomValue( 2.0f ) < 0.30f ) // 30% of the time
			bRandomDoubleJump = true;
	}

	if ( !bIncomingProjectile && !bRandomDoubleJump )
		return false;

	Vector left  = -vecRight;
	Vector right =  vecRight;

	trace_t trLeft, trRight;
	UTIL_TraceLine( WorldSpaceCenter(), WorldSpaceCenter() + left  * 120.0f, MASK_SOLID_BRUSHONLY, this, COLLISION_GROUP_NONE, &trLeft );
	UTIL_TraceLine( WorldSpaceCenter(), WorldSpaceCenter() + right * 120.0f, MASK_SOLID_BRUSHONLY, this, COLLISION_GROUP_NONE, &trRight );

	int dir = 0;
	if ( trLeft.fraction < 0.5f && trRight.fraction >= 0.5f )
		dir = +1;
	else if ( trRight.fraction < 0.5f && trLeft.fraction >= 0.5f )
		dir = -1;
	else
		dir = ( RandomInt( 0, 1 ) == 0 ) ? -1 : +1;

	m_DoubleJumpDir = dir;
	m_bDoubleJumpPending = true;
	m_flDoubleJumpStartTime = gpGlobals->curtime;
	m_DoubleJumpTimer.Start( 0.5f );

	PressDoubleJump( dir );
	return true;
}


//-----------------------------------------------------------------------------------------------------
void CTFBot::UpdateDoubleJump()
{
	if ( !IsPlayerClass( TF_CLASS_SCOUT ) )
		return;

	// Try to start a new double jump if we are free
	if ( !m_bDoubleJumpPending )
	{
		TryStartDoubleJump();
		return;
	}

	// We are in the middle of a double jump
	if ( GetGroundEntity() != NULL )
	{
		m_bDoubleJumpPending = false;
		return;
	}

	if ( m_DoubleJumpTimer.IsElapsed() )
	{
		Vector vecRight;
		AngleVectors( EyeAngles(), NULL, &vecRight, NULL );

		Vector checkDir = ( m_DoubleJumpDir < 0 ) ? -vecRight : vecRight;
		trace_t tr;
		UTIL_TraceLine( WorldSpaceCenter(), WorldSpaceCenter() + checkDir * 80.0f,
						MASK_SOLID_BRUSHONLY, this, COLLISION_GROUP_NONE, &tr );

		int finalDir = m_DoubleJumpDir;
		if ( tr.fraction < 0.4f )
		{
			// Close to a wall, try to jump in the opposite direction.
			finalDir = -m_DoubleJumpDir;
		}

		PressDoubleJump( finalDir );

		m_bDoubleJumpPending = false;
	}
}


//-----------------------------------------------------------------------------------------------------
static bool CanReloadLauncher( CTFBot *me, CTFWeaponBase *launcher )
{
	return launcher->Clip1() < launcher->GetMaxClip1() && me->GetAmmoCount( launcher->GetPrimaryAmmoType() ) > 0;
}


//-----------------------------------------------------------------------------------------------------
CTFWeaponBase *CTFBot::SelectDemomanLauncher( CTFWeaponBase *primary, CTFWeaponBase *secondary, const CKnownEntity *threat )
{
	CTFWeaponBase *pipes = ( primary && primary->HasAmmo() ) ? primary : NULL;

	CTFPipebombLauncher *stickies = dynamic_cast< CTFPipebombLauncher * >( secondary );
	if ( stickies && ( !stickies->HasAmmo() || stickies->GetWeaponProjectileType() == TF_PROJECTILE_PIPEBOMB_PRACTICE ) )
	{
		stickies = NULL;
	}

	if ( !pipes || !stickies )
	{
		return pipes ? pipes : stickies;
	}

	CTFWeaponBase *current = m_Shared.GetActiveTFWeapon();
	if ( current != pipes && current != stickies )
	{
		current = NULL;
	}

	if ( !threat || !threat->GetEntity() || !threat->WasEverVisible() || threat->GetTimeSinceLastSeen() > 5.0f )
	{
		if ( current && CanReloadLauncher( this, current ) )
			return current;

		if ( current != pipes && CanReloadLauncher( this, pipes ) )
			return pipes;

		return ( current && !CanReloadLauncher( this, stickies ) ) ? current : stickies;
	}

	const float pipeRange = 250.0f;
	const float stickyRange = 450.0f;
	const float maxPipeRange = ( current == pipes ) ? 1100.0f : 900.0f;
	const float range = GetRangeTo( threat->GetLastKnownPosition() );

	CTFWeaponBase *desired = current ? current : stickies;
	if ( range < pipeRange )
	{
		desired = pipes;
	}
	else if ( range > stickyRange || threat->GetEntity()->IsBaseObject() )
	{
		desired = stickies;
	}

	CTFWeaponBase *other = ( desired == pipes ) ? stickies : pipes;
	if ( desired->Clip1() <= 0 && other->Clip1() > 0 && range < maxPipeRange )
	{
		desired = other;
	}

	if ( desired != current )
	{
		if ( current && current->Clip1() > 0 && !m_weaponCommitTimer.IsElapsed() )
			return current;

		m_weaponCommitTimer.Start( 2.0f );
	}

	return desired;
}


//-----------------------------------------------------------------------------------------------------
static float EstimateStickyDamage( CTFGrenadePipebombProjectile *sticky, CBaseEntity *victim )
{
	Vector closeSpot;
	victim->CollisionProp()->CalcNearestPoint( sticky->GetAbsOrigin(), &closeSpot );

	const float range = sticky->GetAbsOrigin().DistTo( closeSpot );
	const float radius = sticky->GetDamageRadius();
	if ( range >= radius )
		return 0.0f;

	Vector toVictim = victim->WorldSpaceCenter() - sticky->GetAbsOrigin();
	toVictim.NormalizeInPlace();

	trace_t trace;
	NextBotTraceFilterIgnoreActors filter( NULL, COLLISION_GROUP_NONE );
	UTIL_TraceLine( sticky->GetAbsOrigin() + 8.0f * toVictim, victim->WorldSpaceCenter(), MASK_SOLID_BRUSHONLY, &filter, &trace );
	if ( trace.DidHit() && trace.m_pEnt != victim && !trace.startsolid )
		return 0.0f;

	return sticky->GetDamage() * RemapVal( range, 0.0f, radius, 1.0f, 0.5f );
}


//-----------------------------------------------------------------------------------------------------
bool CTFBot::ShouldDetonateStickies( bool *isTooClose ) const
{
	*isTooClose = false;

	CTFPipebombLauncher *launcher = dynamic_cast< CTFPipebombLauncher * >( Weapon_GetSlot( TF_WPN_TYPE_SECONDARY ) );
	if ( !launcher || launcher->GetPipeBombCount() == 0 || launcher->GetWeaponProjectileType() == TF_PROJECTILE_PIPEBOMB_PRACTICE )
		return false;

	Vector forward;
	const_cast< CTFBot * >( this )->EyeVectors( &forward );

	const float selfDamageRatio = 0.75f;
	float selfDamage = 0.0f;

	CUtlVector< CTFGrenadePipebombProjectile * > armedVector;
	const CUtlVector< CHandle< CTFGrenadePipebombProjectile > > &stickyVector = launcher->GetPipeBombVector();
	FOR_EACH_VEC( stickyVector, i )
	{
		CTFGrenadePipebombProjectile *sticky = stickyVector[i];
		if ( !sticky || gpGlobals->curtime - sticky->m_flCreationTime < sticky->GetLiveTime() )
			continue;

		if ( launcher->GetDetonateMode() == TF_DETONATE_MODE_DOT && GetRangeTo( sticky ) > sticky->GetDamageRadius() )
		{
			Vector toSticky = sticky->WorldSpaceCenter() - const_cast< CTFBot * >( this )->EyePosition();
			toSticky.NormalizeInPlace();

			const float detonateDot = 0.975f;
			if ( DotProduct( toSticky, forward ) < detonateDot )
				continue;
		}

		armedVector.AddToTail( sticky );
		selfDamage += selfDamageRatio * EstimateStickyDamage( sticky, const_cast< CTFBot * >( this ) );
	}

	if ( armedVector.Count() == 0 )
		return false;

	float enemyDamage = 0.0f;
	bool isBuildingReady = false;

	CUtlVector< CKnownEntity > knownVector;
	GetVisionInterface()->CollectKnownEntities( &knownVector );

	FOR_EACH_VEC( knownVector, i )
	{
		CBaseEntity *victim = knownVector[i].GetEntity();
		if ( !victim || knownVector[i].IsObsolete() || !victim->IsAlive() || !IsEnemy( victim ) || GetVisionInterface()->IsIgnored( victim ) )
			continue;

		if ( !knownVector[i].IsVisibleInFOVNow() && knownVector[i].GetTimeSinceLastKnown() > 1.0f )
			continue;

		CTFPlayer *player = ToTFPlayer( victim );
		if ( player && player->m_Shared.IsInvulnerable() )
			continue;

		float damage = 0.0f;
		int hitCount = 0;
		FOR_EACH_VEC( armedVector, s )
		{
			const float stickyDamage = EstimateStickyDamage( armedVector[s], victim );
			if ( stickyDamage > 0.0f )
			{
				damage += stickyDamage;
				++hitCount;
			}
		}

		if ( victim->IsBaseObject() )
		{
			const int enoughStickies = TFGameRules()->IsMannVsMachineMode() ? 5 : 3;
			if ( hitCount >= enoughStickies || ( hitCount > 0 && damage >= victim->GetHealth() ) )
			{
				isBuildingReady = true;
			}
		}
		else
		{
			enemyDamage += damage;
		}
	}

	if ( enemyDamage <= 0.0f && !isBuildingReady )
		return false;

	const float acceptableSelfDamage = 0.4f * GetHealth();
	if ( selfDamage > acceptableSelfDamage && !m_Shared.IsInvulnerable() )
	{
		*isTooClose = true;
		return false;
	}

	return true;
}


//-----------------------------------------------------------------------------------------------------
void CTFBot::Touch( CBaseEntity *pOther )
{
	BaseClass::Touch( pOther );

	CTFPlayer *them = ToTFPlayer( pOther );
	if ( them && IsEnemy( them ) )
	{
		if ( them->m_Shared.IsStealthed() || them->m_Shared.InCond( TF_COND_DISGUISED ) )
		{
			// bumped a spy - they are discovered!
			if ( TFGameRules()->IsMannVsMachineMode() && them->GetTeamNumber() != TF_TEAM_PVE_DEFENDERS )	// we have to build up to knowing that they are a spy in MvM
			{
				SuspectSpy( them );
			}
			else
			{
				RealizeSpy( them );
			}
		}

		// always notice if we bump an enemy
		TheNextBots().OnWeaponFired( them, them->GetActiveTFWeapon() );
	}
}


//-----------------------------------------------------------------------------------------------------
// Avoid penetrating teammates
void CTFBot::AvoidPlayers( CUserCmd *pCmd )
{
	// Turn off the avoid player code.
	if ( !tf_avoidteammates.GetBool() || !tf_avoidteammates_pushaway.GetBool() )
		return;

	Vector forward, right;
	EyeVectors( &forward, &right );

	CUtlVector< CTFPlayer * > playerVector;
	CollectPlayers( &playerVector, GetTeamNumber(), COLLECT_ONLY_LIVING_PLAYERS );

	Vector avoidVector = vec3_origin;

	float tooClose = 50.0f;
	if ( TFGameRules() && TFGameRules()->IsMannVsMachineMode() && GetTeamNumber() != TF_TEAM_PVE_DEFENDERS )
	{
		// bots stay farther apart in MvM mode
		tooClose = 150.0f;
	}

	for( int i=0; i<playerVector.Count(); ++i )
	{
		CTFPlayer *them = playerVector[i];

		if ( IsSelf( them ) )
		{
			continue;
		}

		if ( HasTheFlag() )
		{
			// Don't push around the flag (bomb) carrier.
			// We need this for MvM mode so friendly bots don't
			// move the bomb jumper and cause him to restart.
			continue;
		}

		if ( IsPlayerClass( TF_CLASS_MEDIC ) )
		{
			if ( !them->IsPlayerClass( TF_CLASS_MEDIC ) )
			{
				// medics only avoid other medics, so they stay with their patient
				continue;
			}
		}
		else if ( IsInASquad() )
		{
			// if I'm a non-Medic in a Squad, I'm part of a formation
			continue;
		}

		Vector between = GetAbsOrigin() - them->GetAbsOrigin();
		if ( between.IsLengthLessThan( tooClose ) )
		{
			float range = between.NormalizeInPlace();

			avoidVector += ( 1.0f - ( range / tooClose ) ) * between;
		}
	}

	if ( avoidVector.IsZero() )
	{
		m_Shared.SetSeparation( false );
		m_Shared.SetSeparationVelocity( vec3_origin );
		return;
	}

	avoidVector.NormalizeInPlace();

	m_Shared.SetSeparation( true );

	const float maxSpeed = 50.0f;
	m_Shared.SetSeparationVelocity( avoidVector * maxSpeed );

	float ahead = maxSpeed * DotProduct( forward, avoidVector );
	float side = maxSpeed * DotProduct( right, avoidVector );

	pCmd->forwardmove	+= ahead;
	pCmd->sidemove		+= side;
}


//-----------------------------------------------------------------------------------------------------
void CTFBot::UpdateOnRemove( void )
{
	StopIdleSound();

	BaseClass::UpdateOnRemove();
}


//-----------------------------------------------------------------------------------------------------
int CTFBot::ShouldTransmit( const CCheckTransmitInfo *pInfo )
{
	if ( HasAttribute( USE_BOSS_HEALTH_BAR ) )
	{
		return FL_EDICT_ALWAYS;
	}

	return BaseClass::ShouldTransmit( pInfo );
}


//-----------------------------------------------------------------------------------------------------
void CTFBot::ChangeTeam( int iTeamNum, bool bAutoTeam, bool bSilent, bool bAutoBalance /*= false*/  )
{
	BaseClass::ChangeTeam( iTeamNum, bAutoTeam, bSilent, bAutoBalance );
	
	if ( TFGameRules()->IsMannVsMachineMode() )
	{
		SetPrevMission( CTFBot::NO_MISSION );
		ClearAllAttributes();
		// Clear Sound
		StopIdleSound();
	}
}


//-----------------------------------------------------------------------------------------------------
bool CTFBot::ShouldGib( const CTakeDamageInfo &info )
{
	// only gib giant/miniboss
	if ( TFGameRules()->IsMannVsMachineMode() && ( IsMiniBoss() || GetModelScale() > 1.f ) )
	{
		return true;
	}

	return BaseClass::ShouldGib( info );
}


//-----------------------------------------------------------------------------------------------------
bool CTFBot::IsAllowedToPickUpFlag( void ) const
{
	if ( !BaseClass::IsAllowedToPickUpFlag() )
	{
		return false;
	}

	// only the leader of a squad can pick up the flag
	if ( IsInASquad() && !GetSquad()->IsLeader( const_cast< CTFBot * >( this ) ) )
		return false;

	// mission bots can't pick up the flag
	return !IsOnAnyMission();
}


//-----------------------------------------------------------------------------------------------------
void CTFBot::InitClass( void )
{
	BaseClass::InitClass();
}

void CTFBot::ModifyMaxHealth( int nNewMaxHealth, bool bSetCurrentHealth /*= true*/, bool bAllowModelScaling /*= true*/ )
{
	if ( GetMaxHealth() != nNewMaxHealth )
	{
		static CSchemaAttributeDefHandle pAttrDef_HiddenMaxHealthNonBuffed( "hidden maxhealth non buffed" );
		if ( !pAttrDef_HiddenMaxHealthNonBuffed )
		{
			Warning( "TFBotSpawner: Invalid attribute 'hidden maxhealth non buffed'\n" );
		}
		else
		{
			CAttributeList *pAttrList = GetAttributeList();
			if ( pAttrList )
			{
				pAttrList->SetRuntimeAttributeValue( pAttrDef_HiddenMaxHealthNonBuffed, nNewMaxHealth - GetMaxHealth() );
			}
		}
	}

	if ( bSetCurrentHealth )
	{
		SetHealth( nNewMaxHealth );
	}

	if ( bAllowModelScaling && IsMiniBoss() )
	{
		SetModelScale( m_fModelScaleOverride > 0.0f ? m_fModelScaleOverride : tf_mvm_miniboss_scale.GetFloat() );
		SetViewOffset( GetClassEyeHeight() );
	}
}

//-----------------------------------------------------------------------------------------------------
/**
 * Invoked when a game event occurs
 */
void CTFBot::FireGameEvent( IGameEvent *event )
{
	const char *eventName = event->GetName();

	if ( FStrEq( eventName, "teamplay_point_captured" ) )
	{
		ClearMyControlPoint();

		int whoCapped = event->GetInt( "team" );
		int pointID = event->GetInt( "cp" );

		if ( whoCapped == GetTeamNumber() )
		{
			OnTerritoryCaptured( pointID );
		}
		else
		{
			OnTerritoryLost( pointID );

			m_justLostPointTimer.Start( RandomFloat( 10.0f, 20.0f ) );
		}
	}
	else if ( FStrEq( eventName, "teamplay_point_startcapture" ) )
	{
		int pointID = event->GetInt( "cp" );

		OnTerritoryContested( pointID );
	}
	else if ( FStrEq( eventName, "teamplay_flag_event" ) )
	{
		if ( event->GetInt( "eventtype" ) == TF_FLAGEVENT_PICKUP )
		{
			int iPlayer = event->GetInt( "player" );
			if ( iPlayer == entindex() )
			{
				// I just picked up the flag
				OnPickUp( NULL, NULL );
			}
		}
	}
    else if ( FStrEq( eventName, "player_death" ) )
    {
        int iAttacker = event->GetInt( "attacker" );
        int iVictim   = event->GetInt( "userid" );

		// Did *I* get the kill?
        if ( iAttacker == GetUserID() )
        {
            CTFPlayer *pVictim = ToTFPlayer( UTIL_PlayerByUserId( iVictim ) );
            if ( pVictim )
            {
				m_hVictim = pVictim;

                // Normal kill
                m_flAnger     = Max( 0.0f, m_flAnger - 0.05f );
                m_flCockiness = Min( 1.0f, m_flCockiness + 0.05f );

                bool bWasRevenge = ( event->GetInt( "death_flags" ) & TF_DEATH_REVENGE ) != 0;

                if ( bWasRevenge )
                {
                    // We got a revenge, drop by 30%.
                    m_flAnger = Max( 0.0f, m_flAnger - 0.30f );
                }

                // Update hatred list
                for ( int i = 0; i < m_hatedPlayers.Count(); ++i )
                {
                    if ( m_hatedPlayers[i].m_hPlayer == pVictim )
                    {
                        m_hatedPlayers[i].m_nKillsOnThem++;

                        if ( bWasRevenge || m_hatedPlayers[i].m_nKillsOnThem > m_hatedPlayers[i].m_nDeathsToThem )
                        {
                            m_hatedPlayers.Remove( i );
                        }
                        break;
                    }
                }
            }
        }
    }
}

	
//-----------------------------------------------------------------------------------------------------
void CTFBot::Event_Killed( const CTakeDamageInfo &info )
{
	if ( info.GetAttacker() && !info.GetAttacker()->IsPlayer() && ( info.GetDamageType() & DMG_FALL || info.GetAttacker()->IsBSPModel() ) )
	{
		m_dynaRoute.Died();
	}
	else if ( info.GetAttacker() && info.GetAttacker()->GetTeamNumber() == GetEnemyTeam( GetTeamNumber() ) )
	{
		m_deathSpot = GetAbsOrigin();
		m_deathSpotTimer.Start( 45.0f );
	}

	BaseClass::Event_Killed( info );

    m_hKiller = info.GetAttacker();
	m_iDamageCustom = info.GetDamageCustom();
	m_bKilledByCrit = ( info.GetDamageType() & DMG_CRITICAL ) != 0;

	m_bKilledByRandomCrit = false;
	if ( m_bKilledByCrit ) // Check if our crit was random or not
	{
        CTFPlayer *pTFAttacker = ToTFPlayer( m_hKiller );

		// Backstabs and headshots always crit but are not "random" crits
		if ( pTFAttacker &&
			 !pTFAttacker->m_Shared.IsCritBoosted() &&
			 !pTFAttacker->m_Shared.IsMiniCritBoosted() &&
			 m_iDamageCustom != TF_DMG_CUSTOM_BACKSTAB &&
			 m_iDamageCustom != TF_DMG_CUSTOM_HEADSHOT )
		{
			m_bKilledByRandomCrit = true;
		}
	}

	// We get VERY angry from being randomcritted
	if ( m_bKilledByRandomCrit )
	{
	    m_flAnger = Min( 1.0f, m_flAnger + 0.25f );
	}

	if ( HasProxy() )
	{
		GetProxy()->OnKilled();
	}

	// announce Spies
	if ( TFGameRules()->IsMannVsMachineMode() && GetTeamNumber() == TF_TEAM_PVE_INVADERS )
	{
		if ( IsPlayerClass( TF_CLASS_SPY ) )
		{
			CUtlVector< CTFPlayer * > playerVector;
			CollectPlayers( &playerVector, TF_TEAM_PVE_INVADERS, COLLECT_ONLY_LIVING_PLAYERS );

			int spyCount = 0;
			for( int i=0; i<playerVector.Count(); ++i )
			{
				if ( playerVector[i]->IsPlayerClass( TF_CLASS_SPY ) )
				{
					++spyCount;
				}
			}

			IGameEvent *event = gameeventmanager->CreateEvent( "mvm_mission_update" );
			if ( event )
			{
				event->SetInt( "class", TF_CLASS_SPY );
				event->SetInt( "count", spyCount );
				gameeventmanager->FireEvent( event );
			}
		}
		else if ( IsPlayerClass( TF_CLASS_ENGINEER ) )
		{
			// in MVM, when an engineer dies, we need to decouple his objects so they stay alive when his bot slot gets recycled
			while ( GetObjectCount() > 0 )
			{
				// set to not have owner
				CBaseObject *pObject = GetObject( 0 );
				if ( pObject )
				{
					pObject->SetOwnerEntity( NULL );
					pObject->SetBuilder( NULL );
				}
				RemoveObject( pObject );
			}

			// unown engineer nest if owned any
			for ( int i=0; i<ITFBotHintEntityAutoList::AutoList().Count(); ++i )
			{
				CBaseTFBotHintEntity* pHint = static_cast< CBaseTFBotHintEntity* >( ITFBotHintEntityAutoList::AutoList()[i] );
				if ( pHint->GetOwnerEntity() == this )
				{
					pHint->SetOwnerEntity( NULL );
				}
			}

			CUtlVector< CTFPlayer* > playerVector;
			CollectPlayers( &playerVector, TF_TEAM_PVE_INVADERS, COLLECT_ONLY_LIVING_PLAYERS );
			bool bShouldAnnounceLastEngineerBotDeath = HasAttribute( CTFBot::TELEPORT_TO_HINT );
			if ( bShouldAnnounceLastEngineerBotDeath )
			{
				for ( int i=0; i<playerVector.Count(); ++i )
				{
					if ( playerVector[i] != this && playerVector[i]->IsPlayerClass( TF_CLASS_ENGINEER ) )
					{
						bShouldAnnounceLastEngineerBotDeath = false;
						break;
					}
				}
			}

			if ( bShouldAnnounceLastEngineerBotDeath )
			{
				bool bEngineerTeleporterInTheWorld = false;
				for ( int i=0; i<IBaseObjectAutoList::AutoList().Count(); ++i )
				{
					CBaseObject* pObj = static_cast< CBaseObject* >( IBaseObjectAutoList::AutoList()[i] );
					if ( pObj->GetType() == OBJ_TELEPORTER && pObj->GetTeamNumber() == TF_TEAM_PVE_INVADERS )
					{
						bEngineerTeleporterInTheWorld = true;
					}
				}

				if ( bEngineerTeleporterInTheWorld )
				{
					TFGameRules()->BroadcastSound( 255, "Announcer.MVM_An_Engineer_Bot_Is_Dead_But_Not_Teleporter" );
				}
				else
				{
					TFGameRules()->BroadcastSound( 255, "Announcer.MVM_An_Engineer_Bot_Is_Dead" );
				}
			}
		}

		// remove this bot from following flag
		for ( int i=0; i<ICaptureFlagAutoList::AutoList().Count(); ++i )
		{
			for ( int i=0; i<ICaptureFlagAutoList::AutoList().Count(); ++i )
			{
				CCaptureFlag *flag = static_cast< CCaptureFlag* >( ICaptureFlagAutoList::AutoList()[i] );
				flag->RemoveFollower( this );
			}
		}
	} // MvM

	if ( HasSpawner() )
	{
		GetSpawner()->OnBotKilled( this );
	}

	if ( IsInASquad() )
	{
		LeaveSquad();
	}

	CTFNavArea *lastArea = (CTFNavArea *)GetLastKnownArea();
	if ( lastArea )
	{
		// remove us from old visible set
		NavAreaCollector wasVisible;
		lastArea->ForAllPotentiallyVisibleAreas( wasVisible );

		int i;
		for( i=0; i<wasVisible.m_area.Count(); ++i )
		{
			CTFNavArea *area = (CTFNavArea *)wasVisible.m_area[i];
			area->RemovePotentiallyVisibleActor( this );
		}
	}


	if ( info.GetInflictor() && info.GetInflictor()->GetTeamNumber() != GetTeamNumber() )
	{
		CObjectSentrygun *sentrygun = dynamic_cast< CObjectSentrygun * >( info.GetInflictor() );

		if ( sentrygun )
		{
			// we were killed by an enemy sentry - remember it
			RememberEnemySentry( sentrygun, GetAbsOrigin() );
		}
	}

	StopIdleSound();

    CBaseEntity *pKiller = info.GetAttacker();
    CTFPlayer *pKillerPlayer = ToTFPlayer( pKiller );

    if ( pKillerPlayer && pKillerPlayer != this )
    {
        if ( pKillerPlayer == m_hLastKiller )
            m_nConsecutiveDeathsFromLastKiller++;
        else
        {
            m_hLastKiller = pKillerPlayer;
            m_nConsecutiveDeathsFromLastKiller = 1;
        }

        // Anger from being killed
        m_flAnger = Min( 1.0f, m_flAnger + 0.05f );

        // Domination check
        if ( m_Shared.IsPlayerDominatingMe( pKillerPlayer->entindex() ) ||
             m_nConsecutiveDeathsFromLastKiller >= 3 )
        {
            m_flAnger = Min( 1.0f, m_flAnger + 0.25f );
        }

        // Update "hatred" list
        bool bFound = false;
        for ( int i = m_hatedPlayers.Count() - 1; i >= 0; --i )
        {
            if ( !m_hatedPlayers[i].m_hPlayer )
            {
                m_hatedPlayers.Remove( i );
                continue;
            }

            if ( m_hatedPlayers[i].m_hPlayer == pKillerPlayer )
            {
                m_hatedPlayers[i].m_nDeathsToThem++;
                bFound = true;
                break;
            }
        }
        if ( !bFound && m_hatedPlayers.Count() < 3 )
        {
            HatedPlayerInfo_t info;
            info.m_hPlayer = pKillerPlayer;
            info.m_nDeathsToThem = 1;
            info.m_nKillsOnThem = 0;
            m_hatedPlayers.AddToTail( info );
        }
    }
}


//-----------------------------------------------------------------------------------------------------
CTeamControlPoint *CTFBot::SelectPointToCapture( CUtlVector< CTeamControlPoint * > *captureVector ) const
{
	if ( !captureVector || captureVector->Count() == 0 )
	{
		return NULL;
	}

	if ( captureVector->Count() == 1 )
	{
		// only one choice
		return captureVector->Element(0);
	}

	// if we're capturing a point, stay on it
	if ( const_cast< CTFBot * >( this )->IsCapturingPoint() )
	{
		CTriggerAreaCapture *trigger = const_cast< CTFBot * >( this )->GetControlPointStandingOn();
		if ( trigger )
		{
			return trigger->GetControlPoint();
		}
	}

	// if we're near a point that is being captured, go help (in the event multiple points are being simultaneously captured)
	CTeamControlPoint *closestPoint = SelectClosestControlPointByTravelDistance( captureVector );
	if ( closestPoint )
	{
		bool alwaysUseClosest = false;


		if ( IsPointBeingCaptured( closestPoint ) || alwaysUseClosest )
		{
			return closestPoint;
		}
	}

	// if any point is being captured by our team, go help
	for( int i=0; i<captureVector->Count(); ++i )
	{
		CTeamControlPoint *point = captureVector->Element(i);

		if ( IsPointBeingCaptured( point ) )
		{
			return point;
		}
	}

	// no points are currently being captured - pick the point with the least combat
	CTeamControlPoint *safestPoint = NULL;
	float safestPointCombat = FLT_MAX;
	bool areAllPointsCombatFree = true;

	for( int i=0; i<captureVector->Count(); ++i )
	{
		CTeamControlPoint *point = captureVector->Element(i);
		CTFNavArea *pointArea = TheTFNavMesh()->GetControlPointCenterArea( point->GetPointIndex() );

		if ( !pointArea )
		{
			continue;
		}

		float combat = pointArea->GetCombatIntensity();

		const float minCombat = 0.1f;
		if ( combat > minCombat )
		{
			areAllPointsCombatFree = false;
		}

		if ( combat < safestPointCombat )
		{
			safestPoint = point;
			safestPointCombat = combat;
		}
	}

	// if no points are in combat, pick a random point
	if ( areAllPointsCombatFree )
	{
		const float decisionPeriod = 60.0f;
		int which = entindex() + (int)( gpGlobals->curtime / decisionPeriod );

		return captureVector->Element( which % captureVector->Count() );
	}

	// choose the point with the least combat
	return safestPoint;
}


//---------------------------------------------------------------------------------------------
CTeamControlPoint *CTFBot::SelectPointToDefend( CUtlVector< CTeamControlPoint * > *defendVector ) const
{
	if ( !defendVector || defendVector->Count() == 0 )
		return NULL;

	if ( HasAttribute( CTFBot::PRIORITIZE_DEFENSE ) )
	{
		CTeamControlPoint *closestPoint = SelectClosestControlPointByTravelDistance( defendVector );
		if ( closestPoint )
			return closestPoint;
	}

	const float decisionPeriod = 60.0f;
	int which = entindex();
	if ( !IsPlayerClass( TF_CLASS_ENGINEER ) && !IsPlayerClass( TF_CLASS_SNIPER ) )
	{
		which += (int)( gpGlobals->curtime / decisionPeriod );
	}

	return defendVector->Element( which % defendVector->Count() );
}


//-----------------------------------------------------------------------------------------------------
/**
 * Return the point we have decided to capture or defend
 */
CTeamControlPoint *CTFBot::GetMyControlPoint( void ) const
{
	if ( m_myControlPoint != NULL && !m_evaluateControlPointTimer.IsElapsed() )
	{
		return m_myControlPoint;
	}

	m_evaluateControlPointTimer.Start( RandomFloat( 1.0f, 2.0f ) );

	CUtlVector< CTeamControlPoint * > captureVector;
	TFGameRules()->CollectCapturePoints( const_cast< CTFBot * >( this ), &captureVector );

	CUtlVector< CTeamControlPoint * > defendVector;
	TFGameRules()->CollectDefendPoints( const_cast< CTFBot * >( this ), &defendVector );

	CTeamControlPoint *threatenedPoint = NULL;
	float threatenedRange = FLT_MAX;
	if ( !IsPlayerClass( TF_CLASS_ENGINEER ) && !IsPlayerClass( TF_CLASS_SNIPER ) )
	{
		FOR_EACH_VEC( defendVector, i )
		{
			const float range = GetAbsOrigin().DistTo( defendVector[i]->GetAbsOrigin() );
			if ( range < threatenedRange && IsEnemyCapturingPoint( defendVector[i] ) )
			{
				threatenedPoint = defendVector[i];
				threatenedRange = range;
			}
		}
	}

	bool bOnOffense = ( TFGameRules()->IsAttackDefenseMode() && GetTeamNumber() == TF_TEAM_BLUE );

	// Some attributes and classes prioritize defense (unless we're on the attacking team)
	if ( ( ( IsPlayerClass( TF_CLASS_ENGINEER ) || IsPlayerClass( TF_CLASS_SNIPER ) ) && !bOnOffense ) || HasAttribute( CTFBot::PRIORITIZE_DEFENSE ) )
	{
		if ( defendVector.Count() > 0 )
		{
			m_myControlPoint = threatenedPoint ? threatenedPoint : SelectPointToDefend( &defendVector );
			return m_myControlPoint;
		}
	}

	CTeamControlPoint *capturePoint = SelectPointToCapture( &captureVector );

	if ( threatenedPoint && ( !capturePoint || threatenedRange < GetAbsOrigin().DistTo( capturePoint->GetAbsOrigin() ) ) )
	{
		m_myControlPoint = threatenedPoint;
	}
	else if ( capturePoint )
	{
		m_myControlPoint = capturePoint;
	}
	else
	{
		// otherwise, defend our point(s) from capture
		m_myControlPoint = SelectPointToDefend( &defendVector );
	}

	return m_myControlPoint;
}


//-----------------------------------------------------------------------------------------------------
// Return flag we want to fetch
CCaptureFlag *CTFBot::GetFlagToFetch( void ) const
{
	CUtlVector<CCaptureFlag *> flagsVector;
	int nCarriedFlags = 0;

	// MvM Engineer bot never pick up a flag
	if ( TFGameRules() && TFGameRules()->IsMannVsMachineMode() )
	{
		if ( GetTeamNumber() == TF_TEAM_PVE_INVADERS && IsPlayerClass( TF_CLASS_ENGINEER ) )
		{
			return NULL;
		}

		if( HasAttribute( CTFBot::IGNORE_FLAG ) )
		{
			return NULL;
		}

		if ( TFGameRules()->IsMannVsMachineMode() && HasFlagTaget() )
		{
			return GetFlagTarget();
		}
	}

	// Collect flags
	for ( int i=0; i<ICaptureFlagAutoList::AutoList().Count(); ++i )
	{
		CCaptureFlag *flag = static_cast< CCaptureFlag* >( ICaptureFlagAutoList::AutoList()[i] );

		if ( flag->IsDisabled() )
			continue;

		// If I'm carrying a flag, look for mine and early-out
		if ( HasTheFlag() )
		{
			if ( flag->GetOwnerEntity() == this )
			{
				return flag;
			}
		}

		switch( flag->GetType() )
		{
		case TF_FLAGTYPE_CTF:
			if ( flag->GetTeamNumber() == GetEnemyTeam( GetTeamNumber() ) )
			{
				// we want to steal the other team's flag
				flagsVector.AddToTail( flag );
			}
			break;

		case TF_FLAGTYPE_ATTACK_DEFEND:
		case TF_FLAGTYPE_TERRITORY_CONTROL:
		case TF_FLAGTYPE_INVADE:
			if ( flag->GetTeamNumber() != GetEnemyTeam( GetTeamNumber() ) )
			{
				// we want to move our team's flag or a neutral flag
				flagsVector.AddToTail( flag );
			}
			break;
		}

		if ( flag->IsStolen() )
		{
			nCarriedFlags++;
		}
	}

	CCaptureFlag *pClosestFlag = NULL;
	float flClosestFlagDist = FLT_MAX;
	CCaptureFlag *pClosestUncarriedFlag = NULL;
	float flClosestUncarriedFlagDist = FLT_MAX;

	if ( TFGameRules() && TFGameRules()->IsMannVsMachineMode() )
	{
		int nMinFollower = INT_MAX;

		FOR_EACH_VEC( flagsVector, i )
		{
			CCaptureFlag *pFlag = flagsVector[i];
			if ( pFlag )
			{
				// find the one which needs the most love
				if ( pFlag->GetNumFollowers() < nMinFollower )
				{
					nMinFollower = pFlag->GetNumFollowers();

					pClosestFlag = NULL;
					flClosestFlagDist = FLT_MAX;
					pClosestUncarriedFlag = NULL;
					flClosestUncarriedFlagDist = FLT_MAX;
				}
				
				if ( pFlag->GetNumFollowers() == nMinFollower )
				{
					// Find the closest
					float flDist = ( pFlag->GetAbsOrigin() - GetAbsOrigin() ).LengthSqr();
					if ( flDist < flClosestFlagDist )
					{
						pClosestFlag = pFlag;
						flClosestFlagDist = flDist;
					}

					// Find the closest uncarried
					if ( nCarriedFlags < flagsVector.Count() && !pFlag->IsStolen() )
					{
						if ( flDist < flClosestUncarriedFlagDist )
						{
							pClosestUncarriedFlag = flagsVector[i];
							flClosestUncarriedFlagDist = flDist;
						}
					}
				}
			}
		}
	}
	else
	{
		FOR_EACH_VEC( flagsVector, i )
		{
			if ( flagsVector[i] )
			{
				// Find the closest
				float flDist = ( flagsVector[i]->GetAbsOrigin() - GetAbsOrigin() ).LengthSqr();
				if ( flDist < flClosestFlagDist )
				{
					pClosestFlag = flagsVector[i];
					flClosestFlagDist = flDist;
				}

				// Find the closest uncarried
				if ( nCarriedFlags < flagsVector.Count() && !flagsVector[i]->IsStolen() )
				{
					if ( flDist < flClosestUncarriedFlagDist )
					{
						pClosestUncarriedFlag = flagsVector[i];
						flClosestUncarriedFlagDist = flDist;
					}
				}
			}
		}
	}

	// If we have an uncarried flag, prioritize
	if ( pClosestUncarriedFlag )
		return pClosestUncarriedFlag;

	return pClosestFlag;
}


//-----------------------------------------------------------------------------------------------------
// Return capture zone for our flag(s)
CCaptureZone *CTFBot::GetFlagCaptureZone( void ) const
{
	for( int i=0; i<ICaptureZoneAutoList::AutoList().Count(); ++i )
	{
		CCaptureZone *zone = static_cast< CCaptureZone* >( ICaptureZoneAutoList::AutoList()[i] );
		if ( zone->GetTeamNumber() == GetTeamNumber() )
		{
			return zone;
		}
	}

	return NULL;
}



//-----------------------------------------------------------------------------------------------------
void CTFBot::ClearMyControlPoint( void )
{
	m_myControlPoint = NULL;
	m_evaluateControlPointTimer.Invalidate();
}


//-----------------------------------------------------------------------------------------------------
/**
 * Return true if no enemy has contested any point yet
 */
bool CTFBot::AreAllPointsUncontestedSoFar( void ) const
{
	CTeamControlPointMaster *master = g_hControlPointMasters.Count() ? g_hControlPointMasters[0] : NULL;
	if ( master )
	{
		for( int i=0; i<master->GetNumPoints(); ++i )
		{
			CTeamControlPoint *point = master->GetControlPoint( i );
			
			if ( point && point->HasBeenContested() )
				return false;
		}
	}

	return true;
}


//-----------------------------------------------------------------------------------------------------
// Return true if the given point is being captured
bool CTFBot::IsPointBeingCaptured( CTeamControlPoint *point ) const
{
	if ( point == NULL )
		return false;

	if ( point->LastContestedAt() > 0.0f && ( gpGlobals->curtime - point->LastContestedAt() ) < 5.0f )
	{
		// the point is, or was very recently, contested
		return true;
	}

	return false;
}


//---------------------------------------------------------------------------------------------
bool CTFBot::IsEnemyCapturingPoint( CTeamControlPoint *point ) const
{
	if ( point == NULL || point->GetOwner() != GetTeamNumber() )
		return false;

	const int enemyTeam = GetEnemyTeam( GetTeamNumber() );
	if ( ObjectiveResource()->GetCappingTeam( point->GetPointIndex() ) == enemyTeam )
		return true;

	CUtlVector< CTFPlayer * > enemyVector;
	CollectPlayers( &enemyVector, enemyTeam, COLLECT_ONLY_LIVING_PLAYERS );

	FOR_EACH_VEC( enemyVector, i )
	{
		CTriggerAreaCapture *trigger = enemyVector[i]->GetControlPointStandingOn();
		if ( trigger && trigger->GetControlPoint() == point && enemyVector[i]->IsCapturingPoint() )
			return true;
	}

	return false;
}


//---------------------------------------------------------------------------------------------
// Return true if any point is being captured
bool CTFBot::IsAnyPointBeingCaptured( void ) const
{
	CTeamControlPointMaster *master = g_hControlPointMasters.Count() ? g_hControlPointMasters[0] : NULL;
	if ( master )
	{
		for( int i=0; i<master->GetNumPoints(); ++i )
		{
			CTeamControlPoint *point = master->GetControlPoint( i );

			if ( IsPointBeingCaptured( point ) )
				return true;
		}
	}

	return false;
}


//---------------------------------------------------------------------------------------------
// Return true if we are within a short travel distance of the current point
bool CTFBot::IsNearPoint( CTeamControlPoint *point ) const
{
	CTFNavArea *myArea = GetLastKnownArea();

	if ( !myArea || !point )
	{
		return false;
	}

	CTFNavArea *pointArea = TheTFNavMesh()->GetControlPointCenterArea( point->GetPointIndex() );

	if ( !pointArea )
	{
		return false;
	}

	float travelToPoint = fabs( myArea->GetIncursionDistance( GetTeamNumber() ) - pointArea->GetIncursionDistance( GetTeamNumber() ) );

	return travelToPoint < tf_bot_near_point_travel_distance.GetFloat();
}


//---------------------------------------------------------------------------------------------
// Return time left to capture the point before we lose the game
float CTFBot::GetTimeLeftToCapture( void ) const
{
	if ( TFGameRules()->IsInKothMode() )
	{
		if ( TFGameRules()->GetKothTeamTimer( GetEnemyTeam( GetTeamNumber() ) ) )
		{
			return TFGameRules()->GetKothTeamTimer( GetEnemyTeam( GetTeamNumber() ) )->GetTimeRemaining();
		}
	}
	else if ( TFGameRules()->GetActiveRoundTimer() )
	{
		return TFGameRules()->GetActiveRoundTimer()->GetTimeRemaining();
	}

	return 0.0f;
}


//-----------------------------------------------------------------------------------------------------
// Do internal setup when control point changes
void CTFBot::SetupSniperSpotAccumulation( void )
{
	VPROF_BUDGET( "CTFBot::SetupSniperSpotAccumulation", "NextBot" );

	CBaseEntity *goalEntity = NULL;

	if ( TFGameRules()->GetGameType() == TF_GAMETYPE_ESCORT )
	{
		// try to find a payload cart to guard
		CTeamTrainWatcher *trainWatcher = TFGameRules()->GetPayloadToPush( GetTeamNumber() );

		if ( !trainWatcher )
		{
			trainWatcher = TFGameRules()->GetPayloadToBlock( GetTeamNumber() );
		}

		if ( trainWatcher )
		{
			goalEntity = trainWatcher->GetTrainEntity();
		}
	}
	else if ( TFGameRules()->GetGameType() == TF_GAMETYPE_CP )
	{
		goalEntity = GetMyControlPoint();
	}

	if ( !goalEntity )
	{
		ClearSniperSpots();
		return;
	}

	if ( goalEntity == m_snipingGoalEntity )
	{
		// if goal has moved too much (ie: payload cart), recompute our spots
		Vector toGoal = m_snipingGoalEntity->WorldSpaceCenter() - m_lastSnipingGoalEntityPosition;

		if ( toGoal.IsLengthLessThan( tf_bot_sniper_goal_entity_move_tolerance.GetFloat() ) )
		{
			// already set up
			return;
		}
	}

	ClearSniperSpots();

	int myTeam = GetTeamNumber();
	int enemyTeam = ( myTeam == TF_TEAM_BLUE ) ? TF_TEAM_RED : TF_TEAM_BLUE;

	bool isDefendingPoint = false;
	CTFNavArea *goalEntityArea = NULL;

	if ( TFGameRules()->GetGameType() == TF_GAMETYPE_ESCORT )
	{
		// the cart is owned by the invaders
		isDefendingPoint = ( goalEntity->GetTeamNumber() != myTeam );

		// Note(misyl): This GETNAVAREA_CHECK_GROUND (raw flag) was wrong, and is mapped to a bool of 'anyZ'.
		//   -> goalEntityArea = (CTFNavArea *)TheTFNavMesh()->GetNearestNavArea( goalEntity->WorldSpaceCenter(), GETNAVAREA_CHECK_GROUND, 500.0f );
		// Changed to fix, but maintaining the "anyZ" for compat.
		const bool bAnyZ = true; // compat.
		const bool bCheckLOS = false;
		const bool bCheckGround = true;
		goalEntityArea = (CTFNavArea *)TheTFNavMesh()->GetNearestNavArea( goalEntity->WorldSpaceCenter(), bAnyZ, 500.0f, bCheckLOS, bCheckGround );
	}
	else
	{
		isDefendingPoint = ( GetMyControlPoint()->GetOwner() == myTeam );
		goalEntityArea = TheTFNavMesh()->GetControlPointCenterArea( GetMyControlPoint()->GetPointIndex() );
	}

	// we are sniping a different control point - setup for new point accumulation
	m_sniperVantageAreaVector.RemoveAll();
	m_sniperTheaterAreaVector.RemoveAll();

	if ( !goalEntityArea )
	{
		return;
	}

	for( int i=0; i<TheNavAreas.Count(); ++i )
	{
		CTFNavArea *area = (CTFNavArea *)TheNavAreas[i];

		if ( !area->IsReachableByTeam( myTeam ) || !area->IsReachableByTeam( enemyTeam ) )
		{
			continue;
		}

		if ( area->GetIncursionDistance( enemyTeam ) <= goalEntityArea->GetIncursionDistance( enemyTeam ) )
		{
			m_sniperTheaterAreaVector.AddToTail( area );
		}

		// if this is my point, I can stand on it, or go a bit beyond it
		float myIncursionTolerance = tf_bot_sniper_spot_point_tolerance.GetFloat();

		if ( !isDefendingPoint )
		{
			// not my point, keep back from it a bit
			myIncursionTolerance *= -1.0f;
		}
		
		if ( area->GetIncursionDistance( myTeam ) <= goalEntityArea->GetIncursionDistance( myTeam ) + myIncursionTolerance )
		{
			m_sniperVantageAreaVector.AddToTail( area );
		}
	}

	m_snipingGoalEntity = goalEntity;
	m_lastSnipingGoalEntityPosition = goalEntity->WorldSpaceCenter();
}


//-----------------------------------------------------------------------------------------------------
// Randomly sample points within candidate areas to find good sniping positions
void CTFBot::AccumulateSniperSpots( void )
{
	VPROF_BUDGET( "CTFBot::AccumulateSniperSpots", "NextBot" );

	SetupSniperSpotAccumulation();

	if ( m_sniperVantageAreaVector.Count() == 0 || m_sniperTheaterAreaVector.Count() == 0 )
	{
		// retry every so often to catch cases where the incursion data is invalid during setup time
		// due to blocked/closed off areas, etc.
		if ( m_retrySniperSpotSetupTimer.IsElapsed() )
		{
			// retry
			ClearSniperSpots();
		}

		return;
	}

	SniperSpotInfo info;

	for( int count=0; count<tf_bot_sniper_spot_search_count.GetInt(); ++count )
	{
		// pick a random vantage area to sample
		int which = RandomInt( 0, m_sniperVantageAreaVector.Count()-1 );
		info.m_vantageArea = m_sniperVantageAreaVector[ which ];
		info.m_vantageSpot = info.m_vantageArea->GetRandomPoint();

		// pick a random theater area to sample
		which = RandomInt( 0, m_sniperTheaterAreaVector.Count()-1 );
		info.m_theaterArea = m_sniperTheaterAreaVector[ which ];
		info.m_theaterSpot = info.m_theaterArea->GetRandomPoint();

		info.m_range = ( info.m_vantageSpot - info.m_theaterSpot ).Length();
		if ( info.m_range < tf_bot_sniper_spot_min_range.GetFloat() )
		{
			// not long enough sightline
			continue;
		}

		for( int i=0; i<m_sniperSpotVector.Count(); ++i )
		{
			if ( ( info.m_vantageSpot - m_sniperSpotVector[i].m_vantageSpot ).IsLengthLessThan( tf_bot_sniper_spot_epsilon.GetFloat() ) )
			{
				// too close to existing spot
				continue;
			}
		}

		Vector eyeOffset( 0, 0, 60.0f );
		if ( IsLineOfFireClear( info.m_vantageSpot + eyeOffset, info.m_theaterSpot + eyeOffset ) )
		{
			// valid spot

			// maximize the time it takes the enemy to get to us
			info.m_advantage = info.m_vantageArea->GetIncursionDistance( GetEnemyTeam( GetTeamNumber() ) ) - info.m_theaterArea->GetIncursionDistance( GetEnemyTeam( GetTeamNumber() ) );

			// if we have already maxxed out our sniper spots, replace the worst one if this is better
			if ( m_sniperSpotVector.Count() >= tf_bot_sniper_spot_max_count.GetInt() )
			{
				int worst = -1;

				for( int i=0; i<m_sniperSpotVector.Count(); ++i )
				{
					if ( worst < 0 || m_sniperSpotVector[i].m_advantage < m_sniperSpotVector[ worst ].m_advantage )
					{
						worst = i;
					}
				}

				// if our new spot is better, replace it
				if ( info.m_advantage > m_sniperSpotVector[ worst ].m_advantage )
				{
					m_sniperSpotVector[ worst ] = info;
				}
			}
			else
			{
				m_sniperSpotVector.AddToTail( info );
			}
		}
	}

	if ( IsDebugging( NEXTBOT_BEHAVIOR ) )
	{
		for( int i=0; i<m_sniperSpotVector.Count(); ++i )
		{
			NDebugOverlay::Cross3D( m_sniperSpotVector[i].m_vantageSpot, 5.0f, 255, 0, 255, true, 0.1f );
			NDebugOverlay::Line( m_sniperSpotVector[i].m_vantageSpot, m_sniperSpotVector[i].m_theaterSpot, 0, 200, 0, true, 0.1f );
		}
	}
}



//-----------------------------------------------------------------------------------------------------
void CTFBot::ClearSniperSpots( void )
{
	m_sniperSpotVector.RemoveAll();
	m_sniperVantageAreaVector.RemoveAll();
	m_sniperTheaterAreaVector.RemoveAll();
	m_snipingGoalEntity = NULL;
	m_retrySniperSpotSetupTimer.Start( RandomFloat( 5.0f, 10.0f ) );
}



//---------------------------------------------------------------------------------------------
class CCollectReachableObjects : public ISearchSurroundingAreasFunctor
{
public:
	CCollectReachableObjects( const CTFBot *me, float maxRange, const CUtlVector< CHandle< CBaseEntity > > &potentialVector, CUtlVector< CHandle< CBaseEntity > > *collectionVector ) : m_potentialVector( potentialVector )
	{
		m_me = me;
		m_maxRange = maxRange;
		m_collectionVector = collectionVector;
	}

	virtual bool operator() ( CNavArea *area, CNavArea *priorArea, float travelDistanceSoFar )
	{
		// do any of the potential objects overlap this area?
		FOR_EACH_VEC( m_potentialVector, it )
		{
			CBaseEntity *obj = m_potentialVector[ it ];

			if ( obj && area->Contains( obj->WorldSpaceCenter() ) )
			{
				// reachable - keep it
				if ( !m_collectionVector->HasElement( obj ) )
				{
					m_collectionVector->AddToTail( obj );
				}
			}
		}
		return true;
	}

	virtual bool ShouldSearch( CNavArea *adjArea, CNavArea *currentArea, float travelDistanceSoFar )
	{
		if ( adjArea->IsBlocked( m_me->GetTeamNumber() ) )
		{
			return false;
		}

		if ( travelDistanceSoFar > m_maxRange )
		{
			// too far away
			return false;
		}

		return currentArea->IsContiguous( adjArea );
	}

	const CTFBot *m_me;
	float m_maxRange;
	const CUtlVector< CHandle< CBaseEntity > > &m_potentialVector;
	CUtlVector< CHandle< CBaseEntity > > *m_collectionVector;
};


//
// Search outwards from startSearchArea and collect all reachable objects from the given list that pass the given filter
// Items in selectedObjectVector will be approximately sorted in nearest-to-farthest order (because of SearchSurroundingAreas)
//
void CTFBot::SelectReachableObjects( const CUtlVector< CHandle< CBaseEntity > > &candidateObjectVector, 
									 CUtlVector< CHandle< CBaseEntity > > *selectedObjectVector, 
									 const INextBotFilter &filter, 
									 CNavArea *startSearchArea, 
									 float maxRange ) const
{
	if ( startSearchArea == NULL || selectedObjectVector == NULL )
		return;

	selectedObjectVector->RemoveAll();

	// filter candidate objects
	CUtlVector< CHandle< CBaseEntity > > filteredObjectVector;
	for( int i=0; i<candidateObjectVector.Count(); ++i )
	{
		if ( filter.IsSelected( candidateObjectVector[i] ) )
		{
			filteredObjectVector.AddToTail( candidateObjectVector[i] );
		}
	}

	// only keep those that are reachable by us
	CCollectReachableObjects collector( this, maxRange, filteredObjectVector, selectedObjectVector );
	SearchSurroundingAreas( startSearchArea, collector );
}


//---------------------------------------------------------------------------------------------
bool CTFBot::IsAmmoLow( void ) const
{
	CTFWeaponBase *myWeapon = m_Shared.GetActiveTFWeapon();
	if ( myWeapon )
	{
		if ( myWeapon->GetWeaponID() == TF_WEAPON_WRENCH )
		{
			// wrench is special. it's a melee weapon that wants ammo - metal
			return ( GetAmmoCount( TF_AMMO_METAL ) <= 0 );
		}

		if ( myWeapon->IsMeleeWeapon() )
		{
			// we never run out of ammo with a melee weapon
			return false;
		}

		// no projectile, no ammo needed
		const char *weaponAlias = WeaponIdToAlias( myWeapon->GetWeaponID() );
		if ( weaponAlias )
		{
			WEAPON_FILE_INFO_HANDLE	weaponInfoHandle = LookupWeaponInfoSlot( weaponAlias );
			if ( weaponInfoHandle != GetInvalidWeaponInfoHandle() )
			{
				CTFWeaponInfo *weaponInfo = static_cast< CTFWeaponInfo * >( GetFileWeaponInfoFromHandle( weaponInfoHandle ) );
				if ( weaponInfo && weaponInfo->GetWeaponData( TF_WEAPON_PRIMARY_MODE ).m_iProjectile == TF_PROJECTILE_NONE )
				{
					// we don't shoot anything, so we don't need ammo
					return false;
				}
			}
		}

		const int nPrimaryMax   = const_cast< CTFBot * >( this )->GetMaxAmmo( TF_AMMO_PRIMARY );
		const int nSecondaryMax = const_cast< CTFBot * >( this )->GetMaxAmmo( TF_AMMO_SECONDARY );

		float flPrimaryRatio   = nPrimaryMax   > 0 ? (float)GetAmmoCount( TF_AMMO_PRIMARY )   / (float)nPrimaryMax   : 1.0f;
		float flSecondaryRatio = nSecondaryMax > 0 ? (float)GetAmmoCount( TF_AMMO_SECONDARY ) / (float)nSecondaryMax : 1.0f;

		// Heavy Bot: We are big man, we want to make sure we only go for ammo if we've really shot all our ammo.
        // Our minigun fires two hundred dollar, custom-tooled cartridges at ten thousand rounds per minute.
		if ( IsPlayerClass( TF_CLASS_HEAVYWEAPONS ) )
			return ( flPrimaryRatio < 0.10f );

		// We aren't Heavy. We care about our primary ammo just a bit more.
		if ( flPrimaryRatio < 0.30f )
			return true;

		// We don't care about our secondary ammo that much.
		if ( flSecondaryRatio < 0.20f )
			return true;
	}

	return false;
}


//-----------------------------------------------------------------------------------------------------
bool CTFBot::IsAmmoFull( void ) const
{
	bool isPrimaryFull = GetAmmoCount( TF_AMMO_PRIMARY ) >= const_cast< CTFBot * >( this )->GetMaxAmmo( TF_AMMO_PRIMARY );
	bool isSecondaryFull = GetAmmoCount( TF_AMMO_SECONDARY ) >= const_cast< CTFBot * >( this )->GetMaxAmmo( TF_AMMO_SECONDARY );

	if ( IsPlayerClass( TF_CLASS_ENGINEER ) )
	{
		// wrench is special. it's a melee weapon that wants ammo - metal
		return ( GetAmmoCount( TF_AMMO_METAL ) >= 200 ) && isPrimaryFull && isSecondaryFull;
	}

	return isPrimaryFull && isSecondaryFull;

/*
	CTFWeaponBase *myWeapon = m_Shared.GetActiveTFWeapon();
	if ( myWeapon )
	{
		if ( IsPlayerClass( TF_CLASS_ENGINEER ) )
		{
			// wrench is special. it's a melee weapon that wants ammo - metal
			return ( GetAmmoCount( TF_AMMO_METAL ) >= 200 );
		}

		if ( myWeapon->IsMeleeWeapon() )
		{
			// we never run out of ammo with a melee weapon
			return true;
		}

		// no projectile, no ammo needed
		const char *weaponAlias = WeaponIdToAlias( myWeapon->GetWeaponID() );
		if ( weaponAlias )
		{
			WEAPON_FILE_INFO_HANDLE	weaponInfoHandle = LookupWeaponInfoSlot( weaponAlias );
			if ( weaponInfoHandle != GetInvalidWeaponInfoHandle() )
			{
				CTFWeaponInfo *weaponInfo = static_cast< CTFWeaponInfo * >( GetFileWeaponInfoFromHandle( weaponInfoHandle ) );
				if ( weaponInfo && weaponInfo->GetWeaponData( TF_WEAPON_PRIMARY_MODE ).m_iProjectile == TF_PROJECTILE_NONE )
				{
					// we don't shoot anything, so we don't need ammo
					return true;
				}
			}
		}

		bool isPrimaryFull = GetAmmoCount( TF_AMMO_PRIMARY ) >= const_cast< CTFBot * >( this )->GetMaxAmmo( TF_AMMO_PRIMARY );
		bool isSecondaryFull = GetAmmoCount( TF_AMMO_SECONDARY ) >= const_cast< CTFBot * >( this )->GetMaxAmmo( TF_AMMO_SECONDARY );

		return isPrimaryFull && isSecondaryFull;
	}

	return false;
*/
}


bool CTFBot::IsDormantWhenDead( void ) const
{
	return false;
}


//-----------------------------------------------------------------------------------------------------
/**
 * When someone fires their weapon
 */
void CTFBot::OnWeaponFired( CBaseCombatCharacter *whoFired, CBaseCombatWeapon *weapon )
{
	VPROF_BUDGET( "CTFBot::OnWeaponFired", "NextBot" );

	BaseClass::OnWeaponFired( whoFired, weapon );

	if ( !whoFired || !whoFired->IsAlive() )
		return;

	if ( IsRangeGreaterThan( whoFired, tf_bot_notice_gunfire_range.GetFloat() ) )
		return;

	int noticeChance = 100;

	if ( IsQuietWeapon( (CTFWeaponBase *)weapon ) )
	{
		if ( IsRangeGreaterThan( whoFired, tf_bot_notice_quiet_gunfire_range.GetFloat() ) )
		{
			// too far away to hear in any event
			return;
		}

		switch( GetDifficulty() )
		{
		case EASY:
			noticeChance = 10;
			break;

		case NORMAL:
			noticeChance = 30;
			break;

		case HARD:
			noticeChance = 60;
			break;

		default:
		case EXPERT:
			noticeChance = 90;
			break;
		}

		if ( IsEnvironmentNoisy() )
		{
			// less likely to notice with all the noise
			noticeChance /= 2;
		}
	}
	else if ( IsRangeLessThan( whoFired, 1000.0f ) )
	{
		// loud gunfire in our area - it's now "noisy" for a bit
		m_noisyTimer.Start( 3.0f );
	}

	if ( RandomInt( 1, 100 ) > noticeChance )
	{
		return;
	}

	// notice the gunfire
	GetVisionInterface()->AddKnownEntity( whoFired );
}


//-----------------------------------------------------------------------------------------------------
// Return true if we match the given debug symbol
bool CTFBot::IsDebugFilterMatch( const char *name ) const
{
	// player classname
	if ( !Q_strnicmp( name, const_cast< CTFBot * >( this )->GetPlayerClass()->GetName(), Q_strlen( name ) ) )
	{
		return true;
	}

	return BaseClass::IsDebugFilterMatch( name );
}


//-----------------------------------------------------------------------------------------------------
class CFindClosestPotentiallyVisibleAreaToPos
{
public:
	CFindClosestPotentiallyVisibleAreaToPos( const Vector &pos )
	{
		m_pos = pos;
		m_closeArea = NULL;
		m_closeRangeSq = FLT_MAX;
	}

	bool operator() ( CNavArea *baseArea )
	{
		CTFNavArea *area = (CTFNavArea *)baseArea;

		Vector close;
		area->GetClosestPointOnArea( m_pos, &close );

		float rangeSq = ( close - m_pos ).LengthSqr();
		if ( rangeSq < m_closeRangeSq )
		{
			m_closeArea = area;
			m_closeRangeSq = rangeSq;
		}

		return true;
	}

	Vector m_pos;
	CTFNavArea *m_closeArea;
	float m_closeRangeSq;
};


//-----------------------------------------------------------------------------------------------------
// Update our view to watch where members of the given team will be coming from
void CTFBot::UpdateLookingAroundForIncomingPlayers( bool lookForEnemies )
{
	if ( !m_lookAtEnemyInvasionAreasTimer.IsElapsed() )
		return;

	const float maxLookInterval = 1.0f;
	m_lookAtEnemyInvasionAreasTimer.Start( RandomFloat( 0.333f, maxLookInterval ) );

	float minGazeRange = m_Shared.InCond( TF_COND_ZOOMED ) ? 750.0f : 150.0f;

	CTFNavArea *myArea = GetLastKnownArea();
	if ( myArea )
	{
		int team = GetTeamNumber();

		// if we want to look where teammates come from, we need to pass in
		// the *enemy* team, since the method collects *enemy* invasion areas
		if ( !lookForEnemies )
		{
			team = GetEnemyTeam( team );
		}

		const CUtlVector< CTFNavArea * > &invasionAreaVector = myArea->GetEnemyInvasionAreaVector( team );

		if ( invasionAreaVector.Count() > 0 )
		{
			// try to not look directly at walls
			const int retryCount = 20.0f;
			for( int r=0; r<retryCount; ++r )
			{
				int which = RandomInt( 0, invasionAreaVector.Count()-1 );
				Vector gazeSpot = invasionAreaVector[ which ]->GetRandomPoint() + Vector( 0, 0, 0.75f * HumanHeight );

				if ( IsRangeGreaterThan( gazeSpot, minGazeRange ) && GetVisionInterface()->IsLineOfSightClear( gazeSpot ) )
				{
					// use maxLookInterval so these looks override body aiming from path following
					GetBodyInterface()->AimHeadTowards( gazeSpot, IBody::INTERESTING, maxLookInterval, NULL, "Looking toward enemy invasion areas" );
					break;
				}
			}
		}
	}
}


//-----------------------------------------------------------------------------------------------------
/**
 * Update our view to keep an eye on areas where the enemy will be coming from
 */
void CTFBot::UpdateLookingAroundForEnemies( void )
{
	if ( !m_isLookingAroundForEnemies )
		return;

	if ( HasAttribute( CTFBot::IGNORE_ENEMIES ) )
		return;

	if ( m_Shared.IsControlStunned() )
		return;

	const float maxLookInterval = 1.0f;

	const CKnownEntity *known = GetVisionInterface()->GetPrimaryKnownThreat();

	if ( known )
	{
		if ( known->IsVisibleInFOVNow() )
		{
			if ( IsPlayerClass( TF_CLASS_SPY ) && 
				 GetDifficulty() >= CTFBot::HARD &&
				 m_Shared.InCond( TF_COND_DISGUISED ) &&
				 !m_Shared.IsStealthed() )
			{
				// smart Spies don't look at their victims until it's too late...
				// look around at where *teammates* will be coming from to fool the enemy
				UpdateLookingAroundForIncomingPlayers( LOOK_FOR_FRIENDS );
				return;
			}

			// I see you!
			GetBodyInterface()->AimHeadTowards( known->GetEntity(), IBody::CRITICAL, 1.0f, NULL, "Aiming at a visible threat" );
			return;
		}

/* apparently sounds update last known position...
		if ( known->WasEverVisible() && known->GetTimeSinceLastSeen() < 3.0f )
		{
			// I saw you just a moment ago...
			GetBodyInterface()->AimHeadTowards( known->GetLastKnownPosition() + GetClassEyeHeight(), IBody::IMPORTANT, 1.0f, NULL, "Aiming at a last known threat position" );
			return;
		}
*/

		// known but not currently visible (I know you're around here somewhere)

		// if there is unobstructed space between us, turn around
		if ( IsLineOfSightClear( known->GetEntity(), IGNORE_ACTORS ) )
		{
			Vector toThreat = known->GetEntity()->GetAbsOrigin() - GetAbsOrigin();
			float threatRange = toThreat.NormalizeInPlace();

			float aimError = M_PI/6.0f;

			float s, c;
			FastSinCos( aimError, &s, &c );

			float error = threatRange * s;
			Vector imperfectAimSpot = known->GetEntity()->WorldSpaceCenter();
			imperfectAimSpot.x += RandomFloat( -error, error );
			imperfectAimSpot.y += RandomFloat( -error, error );

			GetBodyInterface()->AimHeadTowards( imperfectAimSpot, IBody::IMPORTANT, 1.0f, NULL, "Turning around to find threat out of our FOV" );
			return;
		}
			
		if ( !IsPlayerClass( TF_CLASS_SNIPER ) )
		{
			// look toward potentially visible area nearest the last known position
			CTFNavArea *myArea = GetLastKnownArea();
			if ( myArea )
			{
				const CTFNavArea *closeArea = NULL;
				CFindClosestPotentiallyVisibleAreaToPos find( known->GetLastKnownPosition() );
				myArea->ForAllPotentiallyVisibleAreas( find );

				closeArea = find.m_closeArea;

				if ( closeArea )
				{
					// try to not look directly at walls
					const int retryCount = 10.0f;
					for( int r=0; r<retryCount; ++r )
					{
						Vector gazeSpot = closeArea->GetRandomPoint() + Vector( 0, 0, 0.75f * HumanHeight );

						if ( GetVisionInterface()->IsLineOfSightClear( gazeSpot ) )
						{
							// use maxLookInterval so these looks override body aiming from path following
							GetBodyInterface()->AimHeadTowards( gazeSpot, IBody::IMPORTANT, maxLookInterval, NULL, "Looking toward potentially visible area near known but hidden threat" );
							return;
						}
					}					

					// can't find a clear line to look along
					if ( IsDebugging( NEXTBOT_VISION | NEXTBOT_ERRORS ) )
					{
						ConColorMsg( Color( 255, 255, 0, 255 ), "%3.2f: %s can't find clear line to look at potentially visible near known but hidden entity %s(#%d)\n", 
										gpGlobals->curtime,
										GetDebugIdentifier(),
										known->GetEntity()->GetClassname(),
										known->GetEntity()->entindex() );
					}
				}
				else if ( IsDebugging( NEXTBOT_VISION | NEXTBOT_ERRORS ) )
				{
					ConColorMsg( Color( 255, 255, 0, 255 ), "%3.2f: %s no potentially visible area to look toward known but hidden entity %s(#%d)\n", 
									gpGlobals->curtime,
									GetDebugIdentifier(),
									known->GetEntity()->GetClassname(),
									known->GetEntity()->entindex() );
				}
			}

			return;
		}
	}

	// no known threat - look toward where enemies will come from
	UpdateLookingAroundForIncomingPlayers( LOOK_FOR_ENEMIES );
}


//---------------------------------------------------------------------------------------------
class CFindVantagePoint : public ISearchSurroundingAreasFunctor
{
public:
	CFindVantagePoint( int enemyTeamIndex )
	{
		m_enemyTeamIndex = enemyTeamIndex;
		m_vantageArea = NULL;
	}

	virtual bool operator() ( CNavArea *baseArea, CNavArea *priorArea, float travelDistanceSoFar )
	{
		CTFNavArea *area = (CTFNavArea *)baseArea;

		CTeam *enemyTeam = GetGlobalTeam( m_enemyTeamIndex );
		for( int i=0; i<enemyTeam->GetNumPlayers(); ++i )
		{
			CTFPlayer *enemy = (CTFPlayer *)enemyTeam->GetPlayer(i);

			if ( !enemy->IsAlive() || !enemy->GetLastKnownArea() )
				continue;

			CTFNavArea *enemyArea = (CTFNavArea *)enemy->GetLastKnownArea();
			if ( enemyArea->IsCompletelyVisible( area ) && !PointInClosedRespawnRoom( area->GetCenter() + Vector( 0, 0, 18 ), GetEnemyTeam( m_enemyTeamIndex ) ) )
			{
				// nearby area from which we can see the enemy team
				m_vantageArea = area;
				return false;
			}
		}

		return true;
	}

	int m_enemyTeamIndex;
	CTFNavArea *m_vantageArea;
};


//-----------------------------------------------------------------------------------------------------
// Return a nearby area where we can see a member of the enemy team
CTFNavArea *CTFBot::FindVantagePoint( float maxTravelDistance ) const
{
	CFindVantagePoint find( GetTeamNumber() == TF_TEAM_BLUE ? TF_TEAM_RED : TF_TEAM_BLUE );
	SearchSurroundingAreas( GetLastKnownArea(), find, maxTravelDistance );
	return find.m_vantageArea;
}


//-----------------------------------------------------------------------------------------------------
/**
 * Return perceived danger of threat (0=none, 1=immediate deadly danger)
 * @todo: Move this to contextual query
 * @todo: Differentiate between potential threats (that sentry up ahead along our route) and immediate threats (the sentry I'm in range of)
 */
float CTFBot::GetThreatDanger( CBaseCombatCharacter *who ) const
{
	if ( who == NULL )
		return 0.0f;

	if ( IsPlayerClass( TF_CLASS_SNIPER ) )
	{
		if ( IsRangeGreaterThan( who, tf_bot_sniper_personal_space_range.GetFloat() ) )
		{
			// far away enemies are no threat to a Sniper
			return 0.0f;
		}
	}

	if ( who->IsPlayer() )
	{
		CTFPlayer *player = ToTFPlayer( who );

		// ubers are scary
		if ( player->m_Shared.IsInvulnerable() )
			return 1.0f;

		switch( player->GetPlayerClass()->GetClassIndex() )
		{
		case TF_CLASS_MEDIC:
			return 0.2f;		// 1/5

		case TF_CLASS_ENGINEER:
		case TF_CLASS_SNIPER:
			return 0.4f;		// 2/5

		case TF_CLASS_SCOUT:
		case TF_CLASS_SPY:
		case TF_CLASS_DEMOMAN:
			return 0.6f;		// 3/5

		case TF_CLASS_SOLDIER:
		case TF_CLASS_HEAVYWEAPONS:
			return 0.8f;		// 4/5

		case TF_CLASS_PYRO:
			return 1.0f;		// 5/5
		}

	}
	else
	{
		// sentry gun
		CObjectSentrygun *sentry = dynamic_cast< CObjectSentrygun * >( who );
		if ( sentry )
		{
			if ( !sentry->IsAlive() || sentry->IsPlacing() || sentry->HasSapper() || sentry->IsPlasmaDisabled() || sentry->IsUpgrading() || sentry->IsBuilding() )
				return 0.0f;

			switch( sentry->GetUpgradeLevel() )
			{
			case 3:		return 1.0f;
			case 2:		return 0.8f;
			default:	return 0.6f;
			}
		}
	}

	return 0.0f;
}


//-----------------------------------------------------------------------------------------------------
/**
 * Return the max range at which we can effectively attack
 */
float CTFBot::GetMaxAttackRange( void ) const
{
	CTFWeaponBase *myWeapon = m_Shared.GetActiveTFWeapon();
	if ( !myWeapon )
		return 0.0f;

	if ( myWeapon->IsMeleeWeapon() )
	{
		return 100.0f;
	}
	
	if ( myWeapon->IsWeapon( TF_WEAPON_FLAMETHROWER ) )
	{
		if ( TFGameRules()->IsMannVsMachineMode() )
		{
			const float flameRange = 350.0f;

			static CSchemaItemDefHandle pItemDef_GiantFlamethrower( "MVM Giant Flamethrower" );

			if ( IsActiveTFWeapon( pItemDef_GiantFlamethrower ) )
			{
				return 2.5f * flameRange;
			}

			return flameRange;
		}

		return 250.0f;
	}

	if ( WeaponID_IsSniperRifle( myWeapon->GetWeaponID() ) )
	{
		// infinite
		return FLT_MAX;
	}

	if ( myWeapon->IsWeapon( TF_WEAPON_ROCKETLAUNCHER ) )
	{
		return 3000.0f;
	}

	// bullet spray weapons, grenades, etc
	// for now, default to infinite so bot always returns fire and doesn't look dumb
	return FLT_MAX;
}


//-----------------------------------------------------------------------------------------------------
/**
 * Return the ideal range at which we can effectively attack
 */
float CTFBot::GetDesiredAttackRange( void ) const
{
	CTFWeaponBase *myWeapon = m_Shared.GetActiveTFWeapon();
	if ( !myWeapon )
		return 0.0f;

	if ( myWeapon->IsWeapon( TF_WEAPON_KNIFE ) )
	{
		// get very close and stab
		return 70.0f;	// 60
	}

	if ( myWeapon->IsMeleeWeapon() )
	{
		return 100.0f;
	}
	
	if ( myWeapon->IsWeapon( TF_WEAPON_FLAMETHROWER ) )
	{
		return 200.0f;
	}

	if ( WeaponID_IsSniperRifle( myWeapon->GetWeaponID() ) )
	{
		// infinite
		return FLT_MAX;
	}

	if ( myWeapon->IsWeapon( TF_WEAPON_ROCKETLAUNCHER ) && !( TFGameRules()->IsMannVsMachineMode() && GetTeamNumber() == TF_TEAM_PVE_DEFENDERS ) )
	{
		return 1250.0f;
	}

	if ( myWeapon->IsWeapon( TF_WEAPON_PIPEBOMBLAUNCHER ) )
	{
		return 750.0f;
	}

	// bullet spray weapons, grenades, etc
	return 500.0f;
}


//-----------------------------------------------------------------------------------------------------
// If we're required to equip a specific weapon, do it.
bool CTFBot::EquipRequiredWeapon( void )
{
	// if we have a required weapon on our stack, it takes precedence (items, etc)
    while ( m_requiredWeaponStack.Count() )
	{
		CHandle<CTFWeaponBase> hRequired = m_requiredWeaponStack.Top();
		CTFWeaponBase *pWeapon = hRequired.Get();

		if ( !pWeapon )
		{
			// Dead or invalid entry, throw it away and try the next one
			PopRequiredWeapon();
			continue;
		}

		if ( m_Shared.GetActiveTFWeapon() == pWeapon )
			return true;

		return Weapon_Switch( pWeapon );
	}

	if ( TheTFBots().IsMeleeOnly() || TFGameRules()->IsInMedievalMode() || HasWeaponRestriction( MELEE_ONLY ) )
	{
		// force use of melee weapons
		Weapon_Switch( Weapon_GetSlot( TF_WPN_TYPE_MELEE ) );
		return true;
	}

	if ( HasWeaponRestriction( PRIMARY_ONLY ) )
	{
		Weapon_Switch( Weapon_GetSlot( TF_WPN_TYPE_PRIMARY ) );
		return true;
	}

	if ( HasWeaponRestriction( SECONDARY_ONLY ) )
	{
		Weapon_Switch( Weapon_GetSlot( TF_WPN_TYPE_SECONDARY ) );
		return true;
	}

	return false;
}


//-----------------------------------------------------------------------------------------------------
static void SwitchToGun( CTFBot *me, CTFWeaponBase *gun )
{
	CTFWeaponBase *current = me->GetActiveTFWeapon();
	if ( !gun || gun == current )
		return;

	const bool isCurrentUsable = current && me->IsCombatWeapon( current ) && !current->IsMeleeWeapon() && ( current->Clip1() != 0 || current->AutoFiresFullClip() );
	if ( isCurrentUsable && !me->m_weaponCommitTimer.IsElapsed() )
		return;

	me->m_weaponCommitTimer.Start( 1.0f );
	me->Weapon_Switch( gun );
}


//-----------------------------------------------------------------------------------------------------
// Equip the best weapon we have to attack the given threat
void CTFBot::EquipBestWeaponForThreat( const CKnownEntity *threat )
{
	if ( EquipRequiredWeapon() )
		return;

#ifdef TF_RAID_MODE
	if ( TFGameRules()->IsRaidMode() )
	{
		if ( HasAttribute( CTFBot::AGGRESSIVE ) )
		{
			// mobs never equip other weapons
			return;
		}

		if ( GetPlayerClass()->GetClassIndex() == TF_CLASS_DEMOMAN && !IsInASquad() )
		{
			// wandering demomen use stickies only
			Weapon_Switch( Weapon_GetSlot( TF_WPN_TYPE_SECONDARY ) );
			return;
		}
	}
#endif // TF_RAID_MODE
	 
	CTFWeaponBase *primary = dynamic_cast< CTFWeaponBase *>( Weapon_GetSlot( TF_WPN_TYPE_PRIMARY ) );
	if ( !IsCombatWeapon( primary ) )
	{
		primary = NULL;
	}

	CTFWeaponBase *secondary = dynamic_cast< CTFWeaponBase *>( Weapon_GetSlot( TF_WPN_TYPE_SECONDARY ) );
	if ( !IsCombatWeapon( secondary ) )
	{
		secondary = NULL;
	}

	if ( TFGameRules()->IsMannVsMachineMode() )
	{
		if ( IsPlayerClass( TF_CLASS_MEDIC ) && IsInASquad() && GetSquad() && !GetSquad()->IsLeader( this ) )
		{
			// always try to heal leader
			Weapon_Switch( Weapon_GetSlot( TF_WPN_TYPE_SECONDARY ) );
			return;
		}

		if ( GetTeamNumber() == TF_TEAM_PVE_INVADERS )
		{
			secondary = NULL;
		}
	}

	CTFWeaponBase *melee = dynamic_cast< CTFWeaponBase *>( Weapon_GetSlot( TF_WPN_TYPE_MELEE ) );
	if ( !IsCombatWeapon( melee ) )
	{
		melee = NULL;
	}

	CTFWeaponBase *gun = NULL;
	if ( primary )
	{
		gun = primary;
	}
	else if ( secondary )
	{
		gun = secondary;
	}
	else
	{
		gun = melee;
	}

	if ( IsPlayerClass( TF_CLASS_DEMOMAN ) )
	{
		CTFWeaponBase *launcher = SelectDemomanLauncher( primary, secondary, threat );
		gun = launcher ? launcher : melee;
		if ( gun )
		{
			Weapon_Switch( gun );
		}

		return;
	}

	if ( IsDifficulty( CTFBot::EASY ) )
	{
		// easy bots always use their primary weapon if they have one
		if ( gun )
		{
			Weapon_Switch( gun );
		}

		return;
	}

	if ( !threat || !threat->WasEverVisible() || threat->GetTimeSinceLastSeen() > 5.0f )
	{
		// no threat - go back to primary weapon so it has a chance to reload
		SwitchToGun( this, gun );
		return;
	}

	// now filter weapons by available ammo
	if ( GetAmmoCount( TF_AMMO_PRIMARY ) <= 0 )
	{
		primary = NULL;
	}

	if ( GetAmmoCount( TF_AMMO_SECONDARY ) <= 0 )
	{
		secondary = NULL;
	}

	if ( gun && gun != melee && !gun->IsEnergyWeapon() && !gun->HasPrimaryAmmo() )
	{
		gun = ( secondary && secondary != gun ) ? secondary : melee;
	}

	// modify our gun choice based on threat situation (range, etc)
	switch( GetPlayerClass()->GetClassIndex() )
	{
	case TF_CLASS_HEAVYWEAPONS:
	case TF_CLASS_SPY:
	case TF_CLASS_MEDIC:
	case TF_CLASS_ENGINEER:
		// primary
		break;

	case TF_CLASS_SCOUT:
		{
			if ( secondary )
			{
				if ( gun && !gun->Clip1() )
				{
					gun = secondary;
				}
			}
		}
		break;

	case TF_CLASS_SOLDIER:
		{
			// if we've emptied our rocket launcher clip and are fighting a nearby threat, switch to our secondary if it is ready to fire
			if ( gun && !gun->Clip1() && !gun->AutoFiresFullClip() )
			{
				if ( secondary && secondary->Clip1() )
				{
					const float closeSoldierRange = 500.0f;
					if ( IsRangeLessThan( threat->GetLastKnownPosition(), closeSoldierRange ) )
					{
						gun = secondary;
					}
				}
			}
		}
		break;

	case TF_CLASS_SNIPER:
		{
			const float closeSniperRange = 750.0f;
			if ( secondary && IsRangeLessThan( threat->GetLastKnownPosition(), closeSniperRange ) )
				gun = secondary;
		}
		break;

	case TF_CLASS_PYRO:
		{
			const float flameRange = 750.0f;
			if ( secondary && IsRangeGreaterThan( threat->GetLastKnownPosition(), flameRange ) )
			{
				gun = secondary;
			}

			// keep flamethrower out to reflect projectiles
			if ( primary && threat->GetEntity() && threat->GetEntity()->IsPlayer() )
			{
				CTFPlayer *enemy = ToTFPlayer( threat->GetEntity() );

				if ( enemy->IsPlayerClass( TF_CLASS_SOLDIER ) || enemy->IsPlayerClass( TF_CLASS_DEMOMAN ) )
				{
					gun = primary;
				}
			}
		}
		break;
	}

	SwitchToGun( this, gun );
}


//-----------------------------------------------------------------------------------------------------
// NOTE: This assumes default weapon loadouts
bool CTFBot::EquipLongRangeWeapon( void )
{
	// no secondary weapons in MvM
	if ( TFGameRules()->IsMannVsMachineMode() && GetTeamNumber() != TF_TEAM_PVE_DEFENDERS )
		return false;

	if ( IsPlayerClass( TF_CLASS_SOLDIER ) || 
		 IsPlayerClass( TF_CLASS_DEMOMAN ) ||
		 IsPlayerClass( TF_CLASS_HEAVYWEAPONS ) ||
		 IsPlayerClass( TF_CLASS_SNIPER ) )
	{
		CBaseCombatWeapon *primary = Weapon_GetSlot( TF_WPN_TYPE_PRIMARY );
		if ( primary )
		{
			if ( GetAmmoCount( TF_AMMO_PRIMARY ) > 0 )
			{
				Weapon_Switch( primary );
				return true;
			}
		}
	}

	// fall back to our secondary (or go right to it if its the only thing we have that has reach)
	CBaseCombatWeapon *secondary = Weapon_GetSlot( TF_WPN_TYPE_SECONDARY );
	if ( secondary )
	{
		if ( GetAmmoCount( TF_AMMO_SECONDARY ) > 0 )
		{
			Weapon_Switch( secondary );
			return true;
		}
	}

	return false;
}


//-----------------------------------------------------------------------------------------------------
// Force us to equip and use this weapon until popped off the required stack
void CTFBot::PushRequiredWeapon( CTFWeaponBase *weapon )
{
    if ( !weapon )
		return;

	m_requiredWeaponStack.Push( weapon );
}


//-----------------------------------------------------------------------------------------------------
// Pop top required weapon off of stack and discard
void CTFBot::PopRequiredWeapon( void )
{
    if ( m_requiredWeaponStack.Count() > 0 )
	{
		m_requiredWeaponStack.Pop();
	}
}


//-----------------------------------------------------------------------------------------------------
// return true if given weapon can be used to attack
bool CTFBot::IsCombatWeapon( CTFWeaponBase *weapon ) const
{
	if ( weapon == MY_CURRENT_GUN )		// MY_CURRENT_GUN == NULL
	{
		weapon = m_Shared.GetActiveTFWeapon();
	}

	if ( weapon )
	{
		switch ( weapon->GetWeaponID() )
		{
		case TF_WEAPON_MEDIGUN:
		case TF_WEAPON_PDA:
		case TF_WEAPON_PDA_ENGINEER_BUILD:
		case TF_WEAPON_PDA_ENGINEER_DESTROY:
		case TF_WEAPON_PDA_SPY:
		case TF_WEAPON_BUILDER:
		case TF_WEAPON_DISPENSER:
		case TF_WEAPON_INVIS:
		case TF_WEAPON_LUNCHBOX:
		case TF_WEAPON_BUFF_ITEM:
		case TF_WEAPON_PUMPKIN_BOMB:
			return false;
		};
	}

	return true;
}


//-----------------------------------------------------------------------------------------------------
// return true if given weapon is a "hitscan" weapon
bool CTFBot::IsHitScanWeapon( CTFWeaponBase *weapon ) const
{
	if ( weapon == MY_CURRENT_GUN )		// MY_CURRENT_GUN == NULL
	{
		weapon = m_Shared.GetActiveTFWeapon();
	}

	if ( weapon )
	{
		switch ( weapon->GetWeaponID() )
		{
		case TF_WEAPON_SHOTGUN_PRIMARY:
		case TF_WEAPON_SHOTGUN_SOLDIER:
		case TF_WEAPON_SHOTGUN_HWG:
		case TF_WEAPON_SHOTGUN_PYRO:
		case TF_WEAPON_SCATTERGUN:
		case TF_WEAPON_SNIPERRIFLE:
		case TF_WEAPON_MINIGUN:
		case TF_WEAPON_SMG:
		case TF_WEAPON_CHARGED_SMG:
		case TF_WEAPON_PISTOL:
		case TF_WEAPON_PISTOL_SCOUT:
		case TF_WEAPON_REVOLVER:
		case TF_WEAPON_SENTRY_BULLET:
		case TF_WEAPON_SENTRY_ROCKET:
		case TF_WEAPON_SENTRY_REVENGE:
		case TF_WEAPON_HANDGUN_SCOUT_PRIMARY:
		case TF_WEAPON_HANDGUN_SCOUT_SECONDARY:
		case TF_WEAPON_SODA_POPPER:
		case TF_WEAPON_SNIPERRIFLE_DECAP:
		case TF_WEAPON_PEP_BRAWLER_BLASTER:
		case TF_WEAPON_SNIPERRIFLE_CLASSIC:
		case TF_WEAPON_PISTOL_PRIMARY:
			return true;
		};
	}

	return false;
}


//-----------------------------------------------------------------------------------------------------
// return true if given weapon "sprays" bullets/fire/etc continuously (ie: not individual rockets/etc)
bool CTFBot::IsContinuousFireWeapon( CTFWeaponBase *weapon ) const
{
	if ( weapon == MY_CURRENT_GUN )
	{
		weapon = m_Shared.GetActiveTFWeapon();
	}

	if ( !IsCombatWeapon( weapon ) )
		return false;

	if ( weapon )
	{
		switch ( weapon->GetWeaponID() )
		{
		case TF_WEAPON_ROCKETLAUNCHER:
		case TF_WEAPON_ROCKETLAUNCHER_DIRECTHIT:
		case TF_WEAPON_GRENADELAUNCHER:
		case TF_WEAPON_CANNON:
		case TF_WEAPON_PIPEBOMBLAUNCHER:
		case TF_WEAPON_PISTOL:
		case TF_WEAPON_PISTOL_SCOUT:
		case TF_WEAPON_FLAREGUN:
		case TF_WEAPON_JAR:
		case TF_WEAPON_COMPOUND_BOW:
		case TF_WEAPON_PISTOL_PRIMARY:
			return false;
		};
	}

	return true;

}


//-----------------------------------------------------------------------------------------------------
// return true if given weapon launches explosive projectiles with splash damage
bool CTFBot::IsExplosiveProjectileWeapon( CTFWeaponBase *weapon ) const
{
	if ( weapon == MY_CURRENT_GUN )
	{
		weapon = m_Shared.GetActiveTFWeapon();
	}

	if ( weapon )
	{
		switch ( weapon->GetWeaponID() )
		{
		case TF_WEAPON_ROCKETLAUNCHER:
		case TF_WEAPON_ROCKETLAUNCHER_DIRECTHIT:
		case TF_WEAPON_GRENADELAUNCHER:
		case TF_WEAPON_CANNON:
		case TF_WEAPON_PIPEBOMBLAUNCHER:
		case TF_WEAPON_JAR:
			return true;
		};
	}

	return false;
}


//-----------------------------------------------------------------------------------------------------
// return true if given weapon has small clip and long reload cost (ie: rocket launcher, etc)
bool CTFBot::IsBarrageAndReloadWeapon( CTFWeaponBase *weapon ) const
{
	if ( weapon == MY_CURRENT_GUN )
	{
		weapon = m_Shared.GetActiveTFWeapon();
	}

	if ( weapon && !weapon->AutoFiresFullClip() )
	{
		switch ( weapon->GetWeaponID() )
		{
		case TF_WEAPON_ROCKETLAUNCHER:
		case TF_WEAPON_ROCKETLAUNCHER_DIRECTHIT:
		case TF_WEAPON_GRENADELAUNCHER:
		case TF_WEAPON_CANNON:
		case TF_WEAPON_PIPEBOMBLAUNCHER:
		case TF_WEAPON_SCATTERGUN:
			return true;
		};
	}

	return false;
}


//-----------------------------------------------------------------------------------------------------
// Return true if given weapon doesn't make much sound when used (ie: spy knife, etc)
bool CTFBot::IsQuietWeapon( CTFWeaponBase *weapon ) const
{
	if ( weapon == MY_CURRENT_GUN )
	{
		weapon = m_Shared.GetActiveTFWeapon();
	}

	if ( weapon ) 
	{
		switch ( weapon->GetWeaponID() )
		{
		case TF_WEAPON_KNIFE:
		case TF_WEAPON_FISTS:
		case TF_WEAPON_PDA:
		case TF_WEAPON_PDA_ENGINEER_BUILD:
		case TF_WEAPON_PDA_ENGINEER_DESTROY:
		case TF_WEAPON_PDA_SPY:
		case TF_WEAPON_BUILDER:
		case TF_WEAPON_MEDIGUN:
		case TF_WEAPON_DISPENSER:
		case TF_WEAPON_INVIS:
		case TF_WEAPON_FLAREGUN:
		case TF_WEAPON_LUNCHBOX:
		case TF_WEAPON_JAR:
		case TF_WEAPON_COMPOUND_BOW:
		case TF_WEAPON_SWORD:
		case TF_WEAPON_CROSSBOW:
			return true;
		};
	}

	return false;
}


//-----------------------------------------------------------------------------------------------------
// Return true if a weapon has no obstructions along the line between the given points
bool CTFBot::IsLineOfFireClear( const Vector &from, const Vector &to ) const
{
	trace_t trace;
	NextBotTraceFilterIgnoreActors botFilter( NULL, COLLISION_GROUP_NONE );
	CTraceFilterIgnoreFriendlyCombatItems ignoreFriendlyCombatFilter( this, COLLISION_GROUP_NONE, GetTeamNumber() );
	CTraceFilterChain filter( &botFilter, &ignoreFriendlyCombatFilter );

	UTIL_TraceLine( from, to, MASK_SOLID_BRUSHONLY, &filter, &trace );

	return !trace.DidHit();
}


//-----------------------------------------------------------------------------------------------------
// Return true if a weapon has no obstructions along the line from our eye to the given position
bool CTFBot::IsLineOfFireClear( const Vector &where ) const
{
	return IsLineOfFireClear( const_cast< CTFBot * >( this )->EyePosition(), where );
}


//-----------------------------------------------------------------------------------------------------
// Return true if a weapon has no obstructions along the line between the given point and entity
bool CTFBot::IsLineOfFireClear( const Vector &from, CBaseEntity *who ) const
{
	trace_t trace;
	NextBotTraceFilterIgnoreActors botFilter( NULL, COLLISION_GROUP_NONE );
	CTraceFilterIgnoreFriendlyCombatItems ignoreFriendlyCombatFilter( this, COLLISION_GROUP_NONE, GetTeamNumber() );
	CTraceFilterChain filter( &botFilter, &ignoreFriendlyCombatFilter );

	UTIL_TraceLine( from, who->WorldSpaceCenter(), MASK_SOLID_BRUSHONLY, &filter, &trace );

	return !trace.DidHit() || trace.m_pEnt == who;
}


//-----------------------------------------------------------------------------------------------------
// Return true if a weapon has no obstructions along the line from our eye to the given entity
bool CTFBot::IsLineOfFireClear( CBaseEntity *who ) const
{
	return IsLineOfFireClear( const_cast< CTFBot * >( this )->EyePosition(), who );
}


//-----------------------------------------------------------------------------------------------------
bool CTFBot::IsEntityBetweenTargetAndSelf( CBaseEntity *other, CBaseEntity *target )
{
	Vector toTarget = target->GetAbsOrigin() - GetAbsOrigin();
	float rangeToTarget = toTarget.NormalizeInPlace();

	Vector toOther = other->GetAbsOrigin() - GetAbsOrigin();
	float rangeToOther = toOther.NormalizeInPlace();

	return rangeToOther < rangeToTarget && DotProduct( toTarget, toOther ) > 0.7071f;
}


//-----------------------------------------------------------------------------------------------------
// Return true if we are sure this player actually is an enemy spy
bool CTFBot::IsKnownSpy( CTFPlayer *player ) const
{
	for( int i=0; i<m_knownSpyVector.Count(); ++i )
	{
		CTFPlayer *spy = m_knownSpyVector[i];
		if ( spy && player->entindex() == spy->entindex() )
		{
			return true;
		}
	}

	return false;
}


//-----------------------------------------------------------------------------------------------------
// Return true if we suspect this player might be an enemy spy
CTFBot::SuspectedSpyInfo_t* CTFBot::IsSuspectedSpy( CTFPlayer *pPlayer )
{
	for( int i=0; i<m_suspectedSpyVector.Count(); ++i )
	{
		SuspectedSpyInfo_t* pSpyInfo = m_suspectedSpyVector[i];
		CTFPlayer* pSpy = pSpyInfo->m_suspectedSpy;
		if ( pSpy && pPlayer->entindex() == pSpy->entindex() )
		{
			return pSpyInfo;
		}
	}

	return NULL;
}


//-----------------------------------------------------------------------------------------------------
// Note that this player might be a spy
void CTFBot::SuspectSpy( CTFPlayer *pPlayer )
{
	SuspectedSpyInfo_t* pSpyInfo = IsSuspectedSpy( pPlayer );

	// Start suspecting this spy if we're not aware of them until now
	if( pSpyInfo == NULL )
	{
		// add to head for LRU effect
		pSpyInfo = new SuspectedSpyInfo_t;
		pSpyInfo->m_suspectedSpy = pPlayer;
		m_suspectedSpyVector.AddToHead( pSpyInfo );
	}
	
	// Suspicious!
	pSpyInfo->Suspect();

	// Too suspicious?
	if( pSpyInfo->TestForRealizing() )
	{
		RealizeSpy( pPlayer );
	}
}

void CTFBot::SuspectedSpyInfo_t::Suspect()
{
	int nCurTime = floor(gpGlobals->curtime);

	// Add our new entry
	m_touchTimes.AddToHead( nCurTime );
}

bool CTFBot::SuspectedSpyInfo_t::TestForRealizing()
{
	// Remove any old entries
	int nCurTime = floor(gpGlobals->curtime);
	int nCutoffTime = nCurTime - tf_bot_suspect_spy_touch_interval.GetInt();

	FOR_EACH_VEC_BACK( m_touchTimes, i )
	{
		if( m_touchTimes[i] <= nCutoffTime )
			m_touchTimes.Remove( i );
	}

	// Add our new entry
	m_touchTimes.AddToHead( nCurTime );
	
	// Setup an array of bools representing the past few seconds that we want
	// to look for suspicious activity
	CUtlVector<bool> vecSeconds;
	vecSeconds.SetSize( tf_bot_suspect_spy_touch_interval.GetInt() );
	FOR_EACH_VEC( vecSeconds, i )
	{
		vecSeconds[i] = false;
	}

	// Go through each time chunk and mark if there was suspicious activity
	FOR_EACH_VEC( m_touchTimes, i )
	{
		int nTouchTime = m_touchTimes[i];
		int nTimeSlot = nCurTime - nTouchTime;

		if( nTimeSlot >= 0 && nTimeSlot < vecSeconds.Count() )
		{
			vecSeconds[nTimeSlot] = true;
		}
	}

	// If all are true, then the spy has been suspicious enough to warrant being realized
	FOR_EACH_VEC( vecSeconds, i )
	{
		if( vecSeconds[i] == false )
		{
			return false;
		}
	}

	return true;
}


bool CTFBot::SuspectedSpyInfo_t::IsCurrentlySuspected()
{
	float flCutoffTime = gpGlobals->curtime - tf_bot_suspect_spy_forget_cooldown.GetFloat();
	if( m_touchTimes.Count() && m_touchTimes.Head() > flCutoffTime )
	{
		return true;
	}

	return false;
}

//-----------------------------------------------------------------------------------------------------
// Note that this player *IS* a spy
void CTFBot::RealizeSpy( CTFPlayer *pPlayer )
{
	// We already know about this spy
	if ( IsKnownSpy( pPlayer ) )
		return;

	// add to head for LRU effect
	m_knownSpyVector.AddToHead( pPlayer );

	// inform my teammates
	SpeakConceptIfAllowed( MP_CONCEPT_PLAYER_CLOAKEDSPY );

	// If I am suspicious of this spy, make everyone around me know that
	// they should be suspicious too
	SuspectedSpyInfo_t* pSuspectInfo = IsSuspectedSpy( pPlayer );
	if( pSuspectInfo && pSuspectInfo->IsCurrentlySuspected() )
	{
		// Tell others around us we've realized there's a spy
		CUtlVector< CTFPlayer * > playerVector;
		CollectPlayers( &playerVector, GetTeamNumber(), COLLECT_ONLY_LIVING_PLAYERS );
		FOR_EACH_VEC( playerVector, i )
		{
			CTFPlayer* pOther = playerVector[i];

			if( !pOther->IsBot() )
				continue;

			//Make sure they're close by
			Vector vecBetween = EyePosition() - pOther->EyePosition();
			if( vecBetween.IsLengthLessThan( 512.f ) )
			{
				// If they dont know about this spy
				CTFBot* pOtherBot = static_cast<CTFBot*>( pOther );
				if( !pOtherBot->IsKnownSpy( pPlayer ) )
				{
					// I was suspicious that they were a spy, make my friend suspicious as well.
					// This will cause them to attack a disguised spy in MvM for a bit.
					pOtherBot->SuspectSpy( pPlayer );

					// Tell them about it
					pOtherBot->RealizeSpy( pPlayer );
				}
			}
		}
	}
	
}


//-----------------------------------------------------------------------------------------------------
// Remove player from spy suspect system
void CTFBot::ForgetSpy( CTFPlayer *pPlayer )
{
	StopSuspectingSpy( pPlayer );
	m_knownSpyVector.FindAndFastRemove( pPlayer );
}

void CTFBot::StopSuspectingSpy( CTFPlayer *pPlayer )
{
	// Find the entry matching this spy
	for( int i=0; i<m_suspectedSpyVector.Count(); ++i )
	{
		SuspectedSpyInfo_t* pSpyInfo = m_suspectedSpyVector[i];
		CTFPlayer* pSpy = pSpyInfo->m_suspectedSpy;
		if ( pSpy && pPlayer->entindex() == pSpy->entindex() )
		{
			delete pSpyInfo;
			m_suspectedSpyVector.Remove(i);
			break;
		}
	}
}


//-----------------------------------------------------------------------------------------------------
// Return the nearest human player on the given team who is looking directly at me
CTFPlayer *CTFBot::GetClosestHumanLookingAtMe( int team ) const
{
	CUtlVector< CTFPlayer * > otherVector;
	CollectPlayers( &otherVector, team, COLLECT_ONLY_LIVING_PLAYERS );

	float closeRange = FLT_MAX;
	CTFPlayer *close = NULL;

	for( int i=0; i<otherVector.Count(); ++i )
	{
		CTFPlayer *other = otherVector[i];

		if ( other->IsBot() )
			continue;

		Vector otherEye, otherForward;
		other->EyePositionAndVectors( &otherEye, &otherForward, NULL, NULL );

		Vector toMe = const_cast< CTFBot * >( this )->EyePosition() - otherEye;
		float range = toMe.NormalizeInPlace();

		if ( range < closeRange )
		{
			const float cosTolerance = 0.98f;
			if ( DotProduct( toMe, otherForward ) > cosTolerance )
			{
				// a human is looking toward me - check LOS
				if ( IsLineOfSightClear( otherEye, IGNORE_NOTHING, other ) )
				{
					close = other;
					closeRange = range;
				}
			}
		}
	}

	return close;
}


//-----------------------------------------------------------------------------------------------------
// become a member of the given squad
void CTFBot::JoinSquad( CTFBotSquad *squad )
{
	if ( squad )
	{
		squad->Join( this );
		m_squad = squad;
	}
}


//-----------------------------------------------------------------------------------------------------
// leave our current squad
void CTFBot::LeaveSquad( void )
{
	if ( m_squad )
	{
		m_squad->Leave( this );
		m_squad = NULL;
	}
}

//-----------------------------------------------------------------------------------------------------
// leave our current squad
void CTFBot::DeleteSquad( void )
{
	if ( m_squad )
	{
		m_squad = NULL;
	}
}

//---------------------------------------------------------------------------------------------
bool CTFBot::IsWeaponRestricted( CTFWeaponBase *weapon ) const
{
	if ( !weapon )
	{
		return false;
	}

	// Get the weapon's loadout slot
	CEconItemView *pEconItemView = weapon->GetAttributeContainer()->GetItem();
	if ( !pEconItemView )
		return false;
	CTFItemDefinition *pItemDef = pEconItemView->GetStaticData();
	if ( !pItemDef )
		return false;
	int iLoadoutSlot = pItemDef->GetLoadoutSlot( GetPlayerClass()->GetClassIndex() );

	if ( HasWeaponRestriction( MELEE_ONLY ) )
	{
		return (iLoadoutSlot != LOADOUT_POSITION_MELEE);
	}

	if ( HasWeaponRestriction( PRIMARY_ONLY ) )
	{
		return (iLoadoutSlot != LOADOUT_POSITION_PRIMARY);
	}

	if ( HasWeaponRestriction( SECONDARY_ONLY ) )
	{
		return (iLoadoutSlot != LOADOUT_POSITION_SECONDARY);
	}

	return false;
}

bool CTFBot::ScriptIsWeaponRestricted( HSCRIPT script ) const
{
	CBaseEntity *pEntity = ToEnt( script );
	if ( !pEntity )
		return true;

	CTFWeaponBase *pWeapon = dynamic_cast< CTFWeaponBase * >( pEntity );
	if ( !pWeapon )
		return true;

	return IsWeaponRestricted( pWeapon );
}

//---------------------------------------------------------------------------------------------
//
// Return true if there is something we want to reflect directly ahead of us
//
bool CTFBot::ShouldFireCompressionBlast( void )
{
	if ( TFGameRules()->IsInTraining() )
	{
		// no reflection in training mode
		return false;
	}

	if ( !tf_bot_pyro_always_reflect.GetBool() )
	{
		if ( IsDifficulty( CTFBot::EASY ) )
		{
			// easy bots can't reflect at all
			return false;
		}

		if ( IsDifficulty( CTFBot::NORMAL ) )
		{
			// normal bots reflect some of the time
			if ( TransientlyConsistentRandomValue( 1.0f ) < 0.5f )
			{
				return false;
			}
		}

		if ( IsDifficulty( CTFBot::HARD ) )
		{
			// hard bots reflect most of the time
			if ( TransientlyConsistentRandomValue( 1.0f ) < 0.1f )
			{
				return false;
			}
		}
	}

	bool shouldPushPlayers = !TFGameRules()->IsMannVsMachineMode() || GetTeamNumber() == TF_TEAM_PVE_DEFENDERS;

	if ( shouldPushPlayers )
	{
		const CKnownEntity *threat = GetVisionInterface()->GetPrimaryKnownThreat( true );
		if ( threat && threat->GetEntity() && threat->GetEntity()->IsPlayer() )
		{
			CTFPlayer *pushVictim = ToTFPlayer( threat->GetEntity() );

			if ( IsRangeLessThan( pushVictim, tf_bot_pyro_shove_away_range.GetFloat() ) )
			{
				// our threat is very close - shove them!

				// always shove ubers
				if ( pushVictim && pushVictim->m_Shared.IsInvulnerable() )
				{
					return true;
				}

				if ( pushVictim->GetGroundEntity() == NULL )
				{
					// they are in the air - juggle them some of the time
					return ( TransientlyConsistentRandomValue( 0.5f ) < 0.5f );
				}

				if ( pushVictim->IsCapturingPoint() )
				{
					// push them off the point!
					return true;
				}

				// be pushy sometimes
				if ( TransientlyConsistentRandomValue( 3.0f ) < 0.5f )
				{
					return true;
				}
			}
		}
	}


	Vector vecEye = EyePosition();
	Vector vecForward, vecRight, vecUp;

	AngleVectors( EyeAngles(), &vecForward, &vecRight, &vecUp );

	Vector vecCenter = vecEye + vecForward * 128;
	Vector vecSize = Vector( 128, 128, 64 );

	const int maxCollectedEntities = 128;
	CBaseEntity	*pObjects[ maxCollectedEntities ];
	int count = UTIL_EntitiesInBox( pObjects, maxCollectedEntities, vecCenter - vecSize, vecCenter + vecSize, FL_CLIENT | FL_GRENADE );

	for ( int i = 0; i < count; i++ )
	{
		CBaseEntity *pObject = pObjects[i];
		if ( pObject == this )
			continue;

		if ( pObject->GetTeamNumber() == GetTeamNumber() )
			continue;

		// should air blast player logic is already done before this loop
		if ( pObject->IsPlayer() )
			continue;

		// is this something I want to deflect?
		if ( !pObject->IsDeflectable() )
			continue;

		if ( FClassnameIs( pObject, "tf_projectile_rocket" ) || FClassnameIs( pObject, "tf_projectile_energy_ball" ) )
		{
			// is it headed right for me?
			Vector vecThemUnitVel = pObject->GetAbsVelocity();
			vecThemUnitVel.z = 0.0f;
			vecThemUnitVel.NormalizeInPlace();

			Vector horzForward( vecForward.x, vecForward.y, 0.0f );
			horzForward.NormalizeInPlace();

			if ( DotProduct( horzForward, vecThemUnitVel ) > -tf_bot_pyro_deflect_tolerance.GetFloat() )
				continue;
		}

		// can I see it?
		if ( !GetVisionInterface()->IsLineOfSightClear( pObject->WorldSpaceCenter() ) )
			continue;

		// bounce it!
		return true;
	}

	return false;
}


//---------------------------------------------------------------------------------------------
// Compute a pseudo random value (0-1) that stays consistent for the 
// given period of time, but changes unpredictably each period.
float CTFBot::TransientlyConsistentRandomValue( float period, int seedValue ) const
{
	CNavArea *area = GetLastKnownArea();
	if ( !area )
	{
		return 0.0f;
	}

	// this term stays stable for 'period' seconds, then changes in an unpredictable way
	int timeMod = (int)( gpGlobals->curtime / period ) + 1;
	return fabs( FastCos( (float)( seedValue + ( entindex() * area->GetID() * timeMod ) ) ) );
}


//---------------------------------------------------------------------------------------------
// Given a target entity, find a target within 'maxSplashRadius' that has clear line of fire
// to both the target entity and to me.
bool CTFBot::FindSplashTarget( CBaseEntity *target, float maxSplashRadius, Vector *splashTarget ) const
{
	if ( !target || !splashTarget )
		return false;

	*splashTarget = target->WorldSpaceCenter();

	const int retryCount = 50;
	for( int i=0; i<retryCount; ++i )
	{
		Vector probe = target->WorldSpaceCenter() + RandomVector( -maxSplashRadius, maxSplashRadius );

		trace_t trace;
		NextBotTraceFilterIgnoreActors filter( NULL, COLLISION_GROUP_NONE );

		UTIL_TraceLine( target->WorldSpaceCenter(), probe, MASK_SOLID_BRUSHONLY, &filter, &trace );
		if ( trace.DidHitWorld() )
		{
			// can we shoot this spot?
			if ( IsLineOfFireClear( trace.endpos ) )
			{
				// yes, found a corner-sticky target
				*splashTarget = trace.endpos;
				return true;
			}
		}
	}

	return false;
}


//---------------------------------------------------------------------------------------------
// Restrict bot's attention to only this entity (or radius around this entity) to the exclusion of everything else
void CTFBot::SetAttentionFocus( CBaseEntity *focusOn )
{
	m_attentionFocusEntity = focusOn;
}


//---------------------------------------------------------------------------------------------
// Remove attention focus restrictions
void CTFBot::ClearAttentionFocus( void )
{
	m_attentionFocusEntity = NULL;
}


//---------------------------------------------------------------------------------------------
bool CTFBot::IsAttentionFocused( void ) const
{
	return m_attentionFocusEntity != NULL;
}


//---------------------------------------------------------------------------------------------
bool CTFBot::IsAttentionFocusedOn( CBaseEntity *who ) const
{
	if ( m_attentionFocusEntity == NULL || who == NULL )
	{
		return false;
	}

	if ( m_attentionFocusEntity->entindex() == who->entindex() )
	{
		// specifically focused on this entity
		return true;
	}

	CTFBotActionPoint *actionPoint = dynamic_cast< CTFBotActionPoint * >( m_attentionFocusEntity.Get() );
	if ( actionPoint )
	{
		// we attend to everything within the action point's radius
		return actionPoint->IsWithinRange( who );
	}

	return false;
}


//---------------------------------------------------------------------------------------------
// Notice the given threat after the given number of seconds have elapsed
void CTFBot::DelayedThreatNotice( CHandle< CBaseEntity > who, float noticeDelay )
{
	float when = gpGlobals->curtime + noticeDelay;

	// if we already have a delayed notice for this threat, ignore the new one unless the delay is less
	for( int i=0; i<m_delayedNoticeVector.Count(); ++i )
	{
		if ( m_delayedNoticeVector[i].m_who == who )
		{
			if ( m_delayedNoticeVector[i].m_when > when )
			{
				// update delay to shorter time
				m_delayedNoticeVector[i].m_when = when;
			}
			return;
		}
	}

	// new notice
	DelayedNoticeInfo delay;
	delay.m_who = who;
	delay.m_when = when;
	m_delayedNoticeVector.AddToTail( delay );
}


//---------------------------------------------------------------------------------------------
void CTFBot::UpdateDelayedThreatNotices( void )
{
	for( int i=0; i<m_delayedNoticeVector.Count(); ++i )
	{
		if ( m_delayedNoticeVector[i].m_when <= gpGlobals->curtime )
		{
			// delay is up - notice this threat
			CBaseEntity *who = m_delayedNoticeVector[i].m_who;

			if ( who )
			{
				if ( who->IsPlayer() )
				{
					CTFPlayer *player = ToTFPlayer( who );
					if ( player->IsPlayerClass( TF_CLASS_SPY ) )
					{
						RealizeSpy( player );
					}
				}

				GetVisionInterface()->AddKnownEntity( who );
			}

			m_delayedNoticeVector.Remove( i );
			--i;
		}
	}
}


//---------------------------------------------------------------------------------------------
void CTFBot::GiveRandomItem( loadout_positions_t loadoutPosition )
{
	CUtlVector< const CEconItemDefinition * > itemVector;

	const CEconItemSchema::ItemDefinitionMap_t& mapItemDefs = ItemSystem()->GetItemSchema()->GetItemDefinitionMap();
	FOR_EACH_MAP_FAST( mapItemDefs, i )
	{
		const CTFItemDefinition *pItemDef = dynamic_cast< const CTFItemDefinition * >( mapItemDefs[i] );

		if ( pItemDef && pItemDef->GetLoadoutSlot( GetPlayerClass()->GetClassIndex() ) == loadoutPosition )
		{
			itemVector.AddToTail( pItemDef );
		}
	}

	if ( itemVector.Count() > 0 )
	{
		int which = RandomInt( 0, itemVector.Count()-1 );

/*
		CBaseCombatWeapon *myMelee = me->Weapon_GetSlot( TF_WPN_TYPE_MELEE );
		me->Weapon_Detach( myMelee );
		UTIL_Remove( myMelee );
*/

		const char *itemName = itemVector[ which ]->GetDefinitionName();
		BotGenerateAndWearItem( this, itemName );
	}
}

// ===== START OF RANDOM BOT LOADOUTS BLOCK =====

//=============================================================================
// Helper used by random loadout selection
bool CanEquipOnClass(CTFItemDefinition* pItemDef, int iClassIndex)
{
	if (pItemDef)
	{
		if (pItemDef->CanBeUsedByAllClasses())
			return true;

		if (pItemDef->GetClassUsability())
		{
			for (int i = 0; i < pItemDef->GetClassUsability()->GetNumBits(); i++)
			{
				if (pItemDef->GetClassUsability()->IsBitSet(i))
				{
					if (i == iClassIndex)
					{
						return true;
					}
				}
			}
		}
	}

	return false;
}

const CEconItemDefinition* CTFBot::GiveRandomItemEx(loadout_positions_t loadoutPosition)
{
	// the schema files every cosmetic, hats included, under "misc" (CTFItemDefinition::BInitFromKV even renames "head" to "misc"),
	// so nothing would ever match HEAD or MISC2. Roll them from the misc pool instead: HEAD = a hat, MISC2 = a medal (or another misc item).
	const bool bWantHat = (loadoutPosition == LOADOUT_POSITION_HEAD);
	const bool bWantMedal = (loadoutPosition == LOADOUT_POSITION_MISC2 && tf_bot_give_items_medals.GetBool());
	const int iAskedSlot = loadoutPosition; // before HEAD and MISC2 are folded into MISC; keeps their rolls apart below
	if (bWantHat || loadoutPosition == LOADOUT_POSITION_MISC2)
		loadoutPosition = LOADOUT_POSITION_MISC;

	if (!IsValidItemSlot(loadoutPosition))
		return NULL;

	// Which items can be rolled only depends on the class, the slot and the kind of cosmetic, so each list is built once and kept.
	// Walking all ~11,600 item definitions on every roll (9 times per roll, on every respawn) is what made the game stutter.
	const int iClass = GetPlayerClass()->GetClassIndex();
	const int iKind = bWantHat ? 1 : (bWantMedal ? 2 : 0);
	static CUtlVector< const CEconItemDefinition* > s_itemLists[TF_CLASS_COUNT_ALL][CLASS_LOADOUT_POSITION_COUNT][3];
	static bool s_bListBuilt[TF_CLASS_COUNT_ALL][CLASS_LOADOUT_POSITION_COUNT][3];
	CUtlVector< const CEconItemDefinition* >& itemVector = s_itemLists[iClass][loadoutPosition][iKind];
	bool& bListBuilt = s_bListBuilt[iClass][loadoutPosition][iKind];

	const CEconItemSchema::ItemDefinitionMap_t& mapItemDefs = ItemSystem()->GetItemSchema()->GetItemDefinitionMap();
	const equip_region_mask_t unMedalRegion = GetItemSchema()->GetEquipRegionBitMaskByName("medal");
	FOR_EACH_MAP_FAST(mapItemDefs, iItem)
	{
		if (bListBuilt)
			break;

		CTFItemDefinition* pItemDef = dynamic_cast<CTFItemDefinition*>(mapItemDefs[iItem]);

		if (!pItemDef->CanBeUsedByBots())
		{
			// if we can't use this item, don't even consider it.
			continue;
		}

		if (pItemDef->GetEconTool())
		{
			// no tools plz
			continue;
		}

		if (pItemDef->IsTool())
		{
			// no tools plz
			continue;
		}

		// compare with the slot this item occupies for THIS class
		bool bCanBeUsedByClass = (CanEquipOnClass(pItemDef, GetPlayerClass()->GetClassIndex()) && pItemDef->GetLoadoutSlot(GetPlayerClass()->GetClassIndex()) == loadoutPosition);

		if (!bCanBeUsedByClass)
		{
			// if you can't create it for this class, don't SPAWN it, dumbass!
			continue;
		}

		if (!IsWearableSlot(loadoutPosition) && !pItemDef->HasEconTag(GetItemSchema()->GetHandleForTag("can_deal_damage")))
		{
			// weapons must be able to deal damage - bots get stuck "using" sandviches/drinks and can't make real use of jars, banners, etc.
			continue;
		}

		if (loadoutPosition == LOADOUT_POSITION_MISC)
		{
			// keep only the kind of cosmetic that was asked for: a hat, a medal or any other misc item
			// (about 97% of the misc items are tournament medals, so they would drown out everything else)
			bool bIsHat = FStrEq(pItemDef->GetDefinitionString("item_slot"), "head");
			bool bIsMedal = (pItemDef->GetEquipRegionMask() & unMedalRegion) != 0;
			// the MvM "GateBot Light" items (models/bots/...) are robot head parts with no equip region, so nothing stops them sitting on top of a hat
			const char* pszModel = pItemDef->GetBasePlayerDisplayModel();
			bool bIsRobotPart = (pszModel && V_stristr(pszModel, "models/bots/"));

			if (bIsHat != bWantHat || bIsMedal != bWantMedal || bIsRobotPart)
				continue;
		}

		// To keep an item away from bots, put "usable_by_bots" "0" in its items_game.txt definition. Revisit this in the future. - saint

		if (pItemDef)
		{
			itemVector.AddToTail(pItemDef);
		}
	}
	bListBuilt = true;

	if (itemVector.Count() > 0)
	{
		// Seeded by the bot, the class and the slot: the same bot rolling the same slot as the same class gets the same item every time,
		// so a bot keeps its loadout instead of getting a new one on every respawn (different bots still get different ones).
		const int aSeed[4] = { GetUserID(), iClass, iAskedSlot, iKind };
		CUniformRandomStream randomize;
		randomize.SetSeed((int)MurmurHash2(aSeed, (int)sizeof(aSeed), 0));
		return itemVector[randomize.RandomInt(0, itemVector.Count() - 1)];
	}

	return NULL;
}

void CTFBot::SelectRandomizedLoadout(void)
{
	if (TFGameRules() && TFGameRules()->IsMannVsMachineMode())
		return;

	// roll weapons first
	for (int iSlot = LOADOUT_POSITION_PRIMARY; iSlot <= LOADOUT_POSITION_PDA2; ++iSlot)
	{
		if (iSlot == LOADOUT_POSITION_UTILITY)
			continue;

		const CEconItemDefinition* pItem = GiveRandomItemEx((loadout_positions_t)iSlot);

		if (pItem)
		{
			BotLoadoutItem_t weapon;
			weapon.pItemDef = pItem;
			weapon.bIsAustralium = false;
			weapon.bHasCheckedIfAustralium = false;
			weapon.bIsKillstreak = false;
			weapon.bHasCheckedIfKillstreak = false;
			weapon.flKillstreakTier = 0;
			weapon.flKillstreakSheen = 0;
			weapon.flKillstreakEffect = 0;
			weapon.flPaintkitQuality = 0;
			vecSavedRandomLoadout.AddToTail(weapon);
		}
	}

	if (!tf_bot_give_items_nocosmetics.GetBool())
	{
		// one cosmetic from each slot, counting down so the hat is granted last (CTFBot::AddItem lets a later item replace an earlier one it clashes with)
		for (int iChosenSlotVal = 2; iChosenSlotVal >= 0; --iChosenSlotVal)
		{
		int iCosmeticSlot = LOADOUT_POSITION_HEAD;

		switch (iChosenSlotVal)
		{
			// 0 is default values above.
			case 1:
			{
				iCosmeticSlot = LOADOUT_POSITION_MISC;
				DevMsg("BOT %s CHOSE SLOT LOADOUT_POSITION_MISC\n", GetPlayerName());
				break;
			}

			case 2:
			{
				iCosmeticSlot = LOADOUT_POSITION_MISC2;
				DevMsg("BOT %s CHOSE SLOT LOADOUT_POSITION_MISC2\n", GetPlayerName());
				break;
			}

			default:
			{
				DevMsg("BOT %s CHOSE SLOT LOADOUT_POSITION_HEAD\n", GetPlayerName());
				break;
			}
		}

		// then cosmetics
		const CEconItemDefinition* pItem = GiveRandomItemEx((loadout_positions_t)iCosmeticSlot);

		if (pItem)
		{
			BotLoadoutItem_t cosmetic;
			cosmetic.pItemDef = pItem;
			cosmetic.bIsAustralium = false;
			cosmetic.bHasCheckedIfAustralium = true;
			cosmetic.bIsKillstreak = false;
			cosmetic.bHasCheckedIfKillstreak = true;
			cosmetic.flKillstreakTier = 0;
			cosmetic.flKillstreakSheen = 0;
			cosmetic.flKillstreakEffect = 0;
			cosmetic.flPaintkitQuality = 0;
			vecSavedRandomLoadout.AddToTail(cosmetic);
		}
		}
	}
}

// modified version that calls AddItem
void TFBotGenerateAndWearItem(CTFBot* pBot, CEconItemView* pItem)
{
	int iClass = pBot->GetPlayerClass()->GetClassIndex();
	int iItemSlot = pItem->GetStaticData()->GetLoadoutSlot(iClass);
	CTFWeaponBase* pWeapon = dynamic_cast<CTFWeaponBase*>(pBot->GetEntityForLoadoutSlot(iItemSlot));

	// wearables are made by AddItem. GiveNamedItem would only leave an unattached copy of them lying around.
	if (IsWearableSlot(iItemSlot) || V_strnicmp(pItem->GetStaticData()->GetItemClass(), "tf_wearable", 11) == 0)
	{
		pBot->AddItem(pItem->GetItemDefinition()->GetDefinitionName(), pItem);
		return;
	}

	// we need to force translating the name here.
	// GiveNamedItem will not translate if we force creating the item
	const char* pTranslatedWeaponName = TranslateWeaponEntForClass(pItem->GetStaticData()->GetItemClass(), iClass);
	CTFWeaponBase* pNewItem = dynamic_cast<CTFWeaponBase*>(pBot->GiveNamedItem(pTranslatedWeaponName, 0, pItem, true));
	if (pNewItem)
	{
		CTFWeaponBuilder* pBuilder = dynamic_cast<CTFWeaponBuilder*>((CBaseEntity*)pNewItem);
		if (pBuilder)
		{
			pBuilder->SetSubType(pBot->GetPlayerClass()->GetData()->m_aBuildable[0]);
		}

		// make sure we removed our current weapon				
		if (pWeapon)
		{
			pBot->Weapon_Detach(pWeapon);
			UTIL_Remove(pWeapon);
		}

		pNewItem->MarkAttachedEntityAsValidated();
		pNewItem->GiveTo(pBot);

		pBot->PostInventoryApplication();
	}
	else
	{
		pBot->AddItem(pItem->GetItemDefinition()->GetDefinitionName());
	}
}

bool TFBotSetPaintkitQuality(CTFBot* pBot, CEconItemView* pItem, int iSlot)
{
	CSteamID ownerSteamID;
	pBot->GetSteamID(&ownerSteamID);
	const char* itemName = pItem->GetItemDefinition()->GetItemDefinitionName();

	// iSlot is a position in the saved list, not a loadout slot - test the item's real slot instead.
	if (IsValidPickupWeaponSlot(pItem->GetStaticData()->GetLoadoutSlot(pBot->GetPlayerClass()->GetClassIndex())))
	{
		const CUtlVector<static_attrib_t>& vecStaticAttribs = pItem->GetStaticData()->GetStaticAttributes();

		FOR_EACH_VEC(vecStaticAttribs, i)
		{
			const static_attrib_t& staticAttrib = vecStaticAttribs[i];

			const CEconItemAttributeDefinition* pAttrDefPaint = GetItemSchema()->GetAttributeDefinitionByName("texture_wear_default");
			if (!pAttrDefPaint)
				return false;

			if (staticAttrib.iDefIndex == pAttrDefPaint->GetDefinitionIndex())
			{
				//killstreaks can be applied to any weapon, so no checking here.
				CAttributeList* pAttrList = pItem->GetAttributeList();
				Assert(pAttrList);

				if (pBot->vecSavedRandomLoadout[iSlot].flPaintkitQuality <= 0)
				{
					//hacky ass way of adding qualities...
					CUtlVector<float> vecWear;
					vecWear.AddToTail(0.2f);
					vecWear.AddToTail(0.4f);
					vecWear.AddToTail(0.6f);
					vecWear.AddToTail(0.8f);
					vecWear.AddToTail(1.0f);

					float flQuality = vecWear.Random();

					pBot->vecSavedRandomLoadout[iSlot].flPaintkitQuality = flQuality;
				}

				pAttrList->SetRuntimeAttributeValue(pAttrDefPaint, pBot->vecSavedRandomLoadout[iSlot].flPaintkitQuality);
				DevMsg("%s's [%i] %s Set Painted Weapon quality to %f\n", pBot->GetPlayerName(), ownerSteamID.GetAccountID(), itemName, pBot->vecSavedRandomLoadout[iSlot].flPaintkitQuality);

				return true;
			}
		}
	}

	return false;
}

// pItem is now a REFERENCE to the caller's pointer, so swapping in the Upgradeable item really reaches the caller.
bool TFBotSetItemAsAustralium(CTFBot* pBot, CEconItemView*& pItem)
{
	//check if we're in a weapon slot. if we are, determine if we should spawn this as a fake AUSTRALIUM.
	int iClass = pBot->GetPlayerClass()->GetClassIndex();
	CSteamID ownerSteamID;
	pBot->GetSteamID(&ownerSteamID);
	const char* itemName = pItem->GetItemDefinition()->GetItemDefinitionName();

	if (IsValidPickupWeaponSlot(pItem->GetStaticData()->GetLoadoutSlot(iClass)))
	{
		const CUtlVector<static_attrib_t>& vecStaticAttribs = pItem->GetStaticData()->GetStaticAttributes();

		FOR_EACH_VEC(vecStaticAttribs, i)
		{
			const static_attrib_t& staticAttrib = vecStaticAttribs[i];

			const CEconItemAttributeDefinition* pAttrDefLimited = GetItemSchema()->GetAttributeDefinitionByName("limited quantity item");
			if (!pAttrDefLimited)
				return false;

			if (staticAttrib.iDefIndex == pAttrDefLimited->GetDefinitionIndex())
			{
				//festives aren't australiums in most cases.
				DevMsg("%s's [%i] %s Australium spawn failed: Festive Weapon\n", pBot->GetPlayerName(), ownerSteamID.GetAccountID(), itemName);
				return false;
			}

			const CEconItemAttributeDefinition* pAttrDefPaint = GetItemSchema()->GetAttributeDefinitionByName("texture_wear_default");
			if (!pAttrDefPaint)
				return false;

			if (staticAttrib.iDefIndex == pAttrDefPaint->GetDefinitionIndex())
			{
				//painted weapons aren't australiums.
				DevMsg("%s's [%i] %s Australium spawn failed: Painted Weapon\n", pBot->GetPlayerName(), ownerSteamID.GetAccountID(), itemName);
				return false;
			}

			const CEconItemAttributeDefinition* pAttrDef = GetItemSchema()->GetAttributeDefinitionByName("BOT ONLY uses australium variant");
			if (!pAttrDef)
				return false;

			if (staticAttrib.iDefIndex == pAttrDef->GetDefinitionIndex())
			{
				//SUCCESS!!
				//reinit any base item as an Upgradable item.
				//fake the strange quality since we can't do functional strange counters on bots
				if (pItem->GetItemDefinition()->IsBaseItem())
				{
					CFmtStr fmtStrCustomizedDefName("Upgradeable %s", pItem->GetItemDefinition()->GetDefinitionName());
					CEconItemDefinition* pItemDef = GetItemSchema()->GetItemDefinitionByName(fmtStrCustomizedDefName.Access());
					if (!pItemDef)
					{
						DevMsg("%s's [%i] %s Australium spawn failed: No Upgradeable variant\n", pBot->GetPlayerName(), ownerSteamID.GetAccountID(), itemName);
						return false;
					}

					CEconItemView* pItemNew = new CEconItemView();
					pItemNew->Init(pItemDef->GetDefinitionIndex(), AE_STRANGE, AE_USE_SCRIPT_VALUE, true);
					delete pItem;      // free the old item the caller gave us
					pItem = pItemNew;  // the caller now owns the new one
				}
				else
				{
					pItem->SetItemQuality(AE_STRANGE);
				}

				//WE ARE AN AUSTRALIUM!

				DevMsg("%s's [%i] %s spawned as an Australium!\n", pBot->GetPlayerName(), ownerSteamID.GetAccountID(), itemName);

				CAttributeList* pAttrList = pItem->GetAttributeList();
				Assert(pAttrList);

				const CEconItemAttributeDefinition* pAttrDefAustralium = GetItemSchema()->GetAttributeDefinitionByName("is australium item");
				if (!pAttrDefAustralium)
					return false;

				pAttrList->SetRuntimeAttributeValue(pAttrDefAustralium, 1.0f);

				const CEconItemAttributeDefinition* pAttrDefStyleOverride = GetItemSchema()->GetAttributeDefinitionByName("item style override");
				if (!pAttrDefStyleOverride)
					return false;

				pAttrList->SetRuntimeAttributeValue(pAttrDefStyleOverride, 1.0f);

				//now find them. should return true at this point
				return (::FindAttribute(pAttrList, pAttrDefAustralium) && ::FindAttribute(pAttrList, pAttrDefStyleOverride));
			}
		}
	}

	DevMsg("%s's [%i] %s Australium spawn failed: No Australium Variant\n", pBot->GetPlayerName(), ownerSteamID.GetAccountID(), itemName);
	return false;
}

// pItem is now a REFERENCE to the caller's pointer, so swapping in the Upgradeable item really reaches the caller.
bool TFBotSetItemAsKillstreak(CTFBot* pBot, CEconItemView*& pItem, int iSlot)
{
	//check if we're in a weapon slot. if we are, determine if we should spawn this as a fake AUSTRALIUM.
	CSteamID ownerSteamID;
	pBot->GetSteamID(&ownerSteamID);
	const char* itemName = pItem->GetItemDefinition()->GetItemDefinitionName();

	// iSlot is a position in the saved list, not a loadout slot - test the item's real slot instead.
	if (IsValidPickupWeaponSlot(pItem->GetStaticData()->GetLoadoutSlot(pBot->GetPlayerClass()->GetClassIndex())))
	{
		//does our weapon do any damage?
		econ_tag_handle_t tagHandle = GetItemSchema()->GetHandleForTag("can_deal_damage");
		if (!pItem->GetItemDefinition()->HasEconTag(tagHandle))
		{
			// are we a medigun?
			if (!FStrEq(pItem->GetStaticData()->GetItemClass(), "tf_weapon_medigun"))
			{
				DevMsg("%s's [%i] %s Killstreak spawn failed: Doesn't deal damage or is not a Medigun\n", pBot->GetPlayerName(), ownerSteamID.GetAccountID(), itemName);
				return false;
			}
		}

		//reinit any base item as an Upgradable item.
		if (pItem->GetItemDefinition()->IsBaseItem())
		{
			// PORT-FIX F5: BDS only replaced its local pItem, so the Upgradeable item was thrown away (and leaked).
			CFmtStr fmtStrCustomizedDefName("Upgradeable %s", pItem->GetItemDefinition()->GetDefinitionName());
			CEconItemDefinition* pItemDef = GetItemSchema()->GetItemDefinitionByName(fmtStrCustomizedDefName.Access());
			if (!pItemDef)
			{
				DevMsg("%s's [%i] %s Killstreak spawn failed: No Upgradeable variant\n", pBot->GetPlayerName(), ownerSteamID.GetAccountID(), itemName);
				return false;
			}

			CEconItemView* pItemNew = new CEconItemView();
			pItemNew->Init(pItemDef->GetDefinitionIndex(), AE_UNIQUE, AE_USE_SCRIPT_VALUE, true);
			delete pItem;      // free the old item the caller gave us
			pItem = pItemNew;  // the caller now owns the new one
		}

		//killstreaks can be applied to any weapon, so no checking here.
		CAttributeList* pAttrList = pItem->GetAttributeList();
		Assert(pAttrList);

		DevMsg("%s's [%i] %s spawned as a Killstreak weapon!\n", pBot->GetPlayerName(), ownerSteamID.GetAccountID(), itemName);

		const CEconItemAttributeDefinition* pAttrDefTier = GetItemSchema()->GetAttributeDefinitionByName("killstreak tier");
		if (!pAttrDefTier)
			return false;

		if (pBot->vecSavedRandomLoadout[iSlot].flKillstreakTier <= 0)
		{
			CUniformRandomStream randomize;
			randomize.SetSeed(pItem->GetItemDefinition()->GetDefinitionIndex());
			int iTierRarity = randomize.RandomInt(0, tf_bot_give_items_killstreak_professional_rarity.GetInt());

			if (iTierRarity == tf_bot_give_items_killstreak_professional_rarity.GetInt())
			{
				DevMsg("%s's [%i] %s chose Professional Killstreak!\n", pBot->GetPlayerName(), ownerSteamID.GetAccountID(), itemName);
				pBot->vecSavedRandomLoadout[iSlot].flKillstreakTier = 3;
			}
			else if (iTierRarity == (tf_bot_give_items_killstreak_professional_rarity.GetInt() / 2))
			{
				DevMsg("%s's [%i] %s chose Specialized Killstreak!\n", pBot->GetPlayerName(), ownerSteamID.GetAccountID(), itemName);
				pBot->vecSavedRandomLoadout[iSlot].flKillstreakTier = 2;
			}
			else
			{
				DevMsg("%s's [%i] %s chose Normal Killstreak!\n", pBot->GetPlayerName(), ownerSteamID.GetAccountID(), itemName);
				pBot->vecSavedRandomLoadout[iSlot].flKillstreakTier = 1;
			}
		}

		pAttrList->SetRuntimeAttributeValue(pAttrDefTier, pBot->vecSavedRandomLoadout[iSlot].flKillstreakTier);

		if (pBot->vecSavedRandomLoadout[iSlot].flKillstreakTier >= 2)
		{
			//sheens
			const CEconItemAttributeDefinition* pAttrDefIdleEffect = GetItemSchema()->GetAttributeDefinitionByName("killstreak idleeffect");
			if (!pAttrDefIdleEffect)
				return false;

			if (pBot->vecSavedRandomLoadout[iSlot].flKillstreakSheen <= 0)
			{
				pBot->vecSavedRandomLoadout[iSlot].flKillstreakSheen = ((float)RandomInt(1, 7));
			}

			DevMsg("%s's [%i] %s set to Killstreak Sheen %f!\n", pBot->GetPlayerName(), ownerSteamID.GetAccountID(), itemName, pBot->vecSavedRandomLoadout[iSlot].flKillstreakSheen);

			pAttrList->SetRuntimeAttributeValue(pAttrDefIdleEffect, pBot->vecSavedRandomLoadout[iSlot].flKillstreakSheen);

			if (pBot->vecSavedRandomLoadout[iSlot].flKillstreakTier == 3)
			{
				//effects
				const CEconItemAttributeDefinition* pAttrDefEffect = GetItemSchema()->GetAttributeDefinitionByName("killstreak effect");
				if (!pAttrDefEffect)
					return false;

				if (pBot->vecSavedRandomLoadout[iSlot].flKillstreakEffect <= 0)
				{
					pBot->vecSavedRandomLoadout[iSlot].flKillstreakEffect = ((float)RandomInt(2002, 2008));
				}

				DevMsg("%s's [%i] %s set to Killstreak Effect %f!\n", pBot->GetPlayerName(), ownerSteamID.GetAccountID(), itemName, pBot->vecSavedRandomLoadout[iSlot].flKillstreakEffect);

				pAttrList->SetRuntimeAttributeValue(pAttrDefEffect, pBot->vecSavedRandomLoadout[iSlot].flKillstreakEffect);
			}
		}

		//return true if we have the tier selected.
		return (::FindAttribute(pAttrList, pAttrDefTier));
	}

	return false;
}

void CTFBot::GiveSavedLoadout(void)
{
	if (TFGameRules() && TFGameRules()->IsMannVsMachineMode())
		return;

	for (int i = 0; i < vecSavedRandomLoadout.Count(); ++i)
	{
		if (vecSavedRandomLoadout[i].pItemDef)
		{
			CEconItemView* pItemData = new CEconItemView();
			CSteamID ownerSteamID;
			GetSteamID(&ownerSteamID);
			pItemData->Init(vecSavedRandomLoadout[i].pItemDef->GetDefinitionIndex(), AE_USE_SCRIPT_VALUE, AE_USE_SCRIPT_VALUE, ownerSteamID.GetAccountID());
			if (pItemData && pItemData->IsValid())
			{
				const char* itemName = pItemData->GetItemDefinition()->GetItemDefinitionName();
				DevMsg("GIVING %s TO BOT %s [%i]\n", itemName, GetPlayerName(), ownerSteamID.GetAccountID());

				CUniformRandomStream randomize;
				randomize.SetSeed(pItemData->GetItemDefinition()->GetDefinitionIndex());

				//set the paintkit quality if we have one.
				bool painted = TFBotSetPaintkitQuality(this, pItemData, i);

				//australium
				if (!painted && !tf_bot_give_items_skip_australiums.GetBool())
				{
					if (!vecSavedRandomLoadout[i].bIsAustralium)
					{
						if (!vecSavedRandomLoadout[i].bHasCheckedIfAustralium)
						{
							//note: not all weapons can be australiums, so this can be rarer than what the cvar states.
							int rarity = tf_bot_give_items_australium_rarity.GetInt();

							if (randomize.RandomInt(1, rarity) == rarity)
							{
								DevMsg("%s's [%i] %s CAN spawn as an Australium!\n", GetPlayerName(), ownerSteamID.GetAccountID(), itemName);
								vecSavedRandomLoadout[i].bIsAustralium = TFBotSetItemAsAustralium(this, pItemData);
							}
							else
							{
								vecSavedRandomLoadout[i].bIsAustralium = false;
							}

							vecSavedRandomLoadout[i].bHasCheckedIfAustralium = true;
						}
					}
					else
					{
						TFBotSetItemAsAustralium(this, pItemData);
					}
				}
				else
				{
					vecSavedRandomLoadout[i].bIsAustralium = false;
					vecSavedRandomLoadout[i].bHasCheckedIfAustralium = true;
				}

				//killstreaks
				if (tf_bot_give_items_killstreak.GetBool())
				{
					if (!vecSavedRandomLoadout[i].bIsKillstreak)
					{
						if (!vecSavedRandomLoadout[i].bHasCheckedIfKillstreak)
						{
							int rarity = tf_bot_give_items_killstreak_rarity.GetInt();

							if (randomize.RandomInt(1, rarity) == rarity)
							{
								DevMsg("%s's [%i] %s CAN spawn as a Killstreak!\n", GetPlayerName(), ownerSteamID.GetAccountID(), itemName);
								vecSavedRandomLoadout[i].bIsKillstreak = TFBotSetItemAsKillstreak(this, pItemData, i);
							}
							else
							{
								vecSavedRandomLoadout[i].bIsKillstreak = false;
							}

							vecSavedRandomLoadout[i].bHasCheckedIfKillstreak = true;
						}
					}
					else
					{
						TFBotSetItemAsKillstreak(this, pItemData, i);
					}
				}
				else
				{
					vecSavedRandomLoadout[i].bIsKillstreak = false;
					vecSavedRandomLoadout[i].bHasCheckedIfKillstreak = true;
					vecSavedRandomLoadout[i].flKillstreakTier = 0;
					vecSavedRandomLoadout[i].flKillstreakSheen = 0;
					vecSavedRandomLoadout[i].flKillstreakEffect = 0;
				}

				TFBotGenerateAndWearItem(this, pItemData);
			}
			// The weapon entity keeps its own copy of the item, so it is safe to free ours here.
			delete pItemData;
		}
	}

	DevMsg("BOT %s ENDED UP WITH %i WEARABLES\n", GetPlayerName(), GetNumWearables());
}

void CTFBot::HandleLoadout(void)
{
	if (TFGameRules() && TFGameRules()->IsMannVsMachineMode())
		return;

	if (!m_InitialLoadoutLoadTimer.IsElapsed())
		return;

	// 1 = skip the Steam test.
	bool bLoggedIntoSteam = tf_bot_give_items_nosteamcheck.GetBool() || (steamapicontext && steamapicontext->SteamUser() && steamapicontext->SteamUser()->BLoggedOn());

	if (bLoggedIntoSteam && tf_bot_give_items.GetBool())
	{
		const double flStart = Plat_FloatTime();
		if (vecSavedRandomLoadout.Count() > 0)
		{
			GiveSavedLoadout();
		}
		else
		{
			SelectRandomizedLoadout();
			GiveSavedLoadout();
		}
		DevMsg("BOT %s GOT ITS LOADOUT IN %.2f ms\n", GetPlayerName(), (Plat_FloatTime() - flStart) * 1000.0);
	}

	m_InitialLoadoutLoadTimer.Invalidate();
}

void CTFBot::ResetLoadout(void)
{
	if (TFGameRules() && TFGameRules()->IsMannVsMachineMode())
		return;

	bool bLoggedIntoSteam = tf_bot_give_items_nosteamcheck.GetBool() || (steamapicontext && steamapicontext->SteamUser() && steamapicontext->SteamUser()->BLoggedOn());
	if (bLoggedIntoSteam && tf_bot_give_items.GetBool() && !(TFGameRules() && TFGameRules()->IsMannVsMachineMode()))
	{
		const double flStart = Plat_FloatTime();
		vecSavedRandomLoadout.RemoveAll();
		SelectRandomizedLoadout();
		DevMsg("BOT %s ROLLED A LOADOUT IN %.2f ms\n", GetPlayerName(), (Plat_FloatTime() - flStart) * 1000.0);
		// the saved loadout now belongs to this class, so respawning as the same class keeps it (Spawn only calls us when the class changed)
		iOldClassIndex = GetPlayerClass()->GetClassIndex();
	}
}

void CTFBot::Regenerate(bool bRefillHealthAndAmmo)
{
	BaseClass::Regenerate(bRefillHealthAndAmmo);

	m_InitialLoadoutLoadTimer.Start(RandomFloat(TFBOT_MIN_LOADOUT_WAIT, TFBOT_MAX_LOADOUT_WAIT));
}

void CTFBot::HandleCommand_JoinClass(const char* pClassName, bool bAllowSpawn)
{
	iOldClassIndex = GetPlayerClass()->GetClassIndex();

	BaseClass::HandleCommand_JoinClass(pClassName, bAllowSpawn);

	m_InitialLoadoutLoadTimer.Start(RandomFloat(TFBOT_MIN_LOADOUT_WAIT, TFBOT_MAX_LOADOUT_WAIT) + TFBOT_CLASSSWITCH_LOADOUT_DELAY);
}

// ===== END OF RANDOM BOT LOADOUTS BLOCK =====


//---------------------------------------------------------------------------------------------
bool CTFBot::IsSquadmate( CTFPlayer *who ) const
{
	if ( !m_squad || !who || !who->IsBotOfType( TF_BOT_TYPE ) )
		return false;

	return GetSquad() == ToTFBot( who )->GetSquad();
}


//---------------------------------------------------------------------------------------------
// Set Spy disguise to be a class that someone on the enemy team is actually using
void CTFBot::DisguiseAsMemberOfEnemyTeam( void )
{
	CUtlVector< CTFPlayer * > enemyVector;
	CollectPlayers( &enemyVector, GetEnemyTeam( GetTeamNumber() ) );

	int disguise = RandomInt( TF_FIRST_NORMAL_CLASS, TF_LAST_NORMAL_CLASS-1 );

	if ( enemyVector.Count() > 0 )
	{
		disguise = enemyVector[ RandomInt( 0, enemyVector.Count()-1 ) ]->GetPlayerClass()->GetClassIndex();
	}

	m_Shared.Disguise( GetEnemyTeam( GetTeamNumber() ), disguise );
}


//---------------------------------------------------------------------------------------------
void CTFBot::ClearTags( void )
{
	m_tags.RemoveAll();
}


//---------------------------------------------------------------------------------------------
void CTFBot::AddTag( const char *tag )
{
	if ( !HasTag( tag ) )
	{
		m_tags.AddToTail( CFmtStr( "%s", tag ) );
	}
}


//---------------------------------------------------------------------------------------------
void CTFBot::RemoveTag( const char *tag )
{
	for ( int i=0; i<m_tags.Count(); ++i )
	{
		if ( FStrEq( tag, m_tags[i] ) )
		{
			m_tags.Remove(i);
			return;
		}
	}
}


//---------------------------------------------------------------------------------------------
// TODO: Make this an efficient lookup/match
bool CTFBot::HasTag( const char *tag )
{
	for( int i=0; i<m_tags.Count(); ++i )
	{
		if ( FStrEq( tag, m_tags[i] ) )
		{
			return true;
		}
	}

	return false;
}


//---------------------------------------------------------------------------------------------
void CTFBot::ScriptGetAllTags( HSCRIPT hTable )
{
	for ( int i = 0; i < m_tags.Count(); i++ )
	{
		g_pScriptVM->SetValue( hTable, CFmtStr( "%d", i ), m_tags[ i ] );
	}
}


//---------------------------------------------------------------------------------------------
CBaseObject *CTFBot::GetNearestKnownSappableTarget( void )
{
	CUtlVector< CKnownEntity > knownVector;
	GetVisionInterface()->CollectKnownEntities( &knownVector );

	CBaseObject *closeObject = NULL;
	float closeObjectRangeSq = 500.0f * 500.0f;

	for( int i=0; i<knownVector.Count(); ++i )
	{
		CBaseObject *enemyObject = dynamic_cast< CBaseObject * >( knownVector[i].GetEntity() );
		if ( enemyObject && !enemyObject->HasSapper() && IsEnemy( enemyObject ) )
		{
			float rangeSq = GetRangeSquaredTo( enemyObject );
			if ( rangeSq < closeObjectRangeSq )
			{
				closeObjectRangeSq = rangeSq;
				closeObject = enemyObject;
			}		
		}
	}

	return closeObject;
}


//-----------------------------------------------------------------------------------------
Action< CTFBot > *CTFBot::OpportunisticallyUseWeaponAbilities( void )
{
	if ( !m_opportunisticTimer.IsElapsed() )
	{
		return NULL;
	}

	m_opportunisticTimer.Start( RandomFloat( 0.1f, 0.2f ) );


	// if I'm wearing a charge shield, use it!
	if ( IsPlayerClass( TF_CLASS_DEMOMAN ) && m_Shared.IsShieldEquipped() )
	{
		Vector forward;
		EyeVectors( &forward );
		bool bShouldCharge = GetLocomotionInterface()->IsPotentiallyTraversable( GetAbsOrigin(), GetAbsOrigin() + 100.0f * forward, ILocomotion::IMMEDIATELY );
		if ( HasAttribute( CTFBot::AIR_CHARGE_ONLY ) && ( GetGroundEntity() || GetAbsVelocity().z > 0 ) )
		{
			bShouldCharge = false;
		}

		if ( bShouldCharge )
		{
			PressAltFireButton();
		}
	}
	// if I'm wearing parachute, check if I should activate my parachute
	else if ( m_Shared.IsParachuteEquipped() )
	{
		bool bIsBurning = m_Shared.InCond( TF_COND_BURNING );
		float flHealthPercent = (float)GetHealth() / GetMaxHealth();
		const float flHealthThreshold = 0.5f;
		// should I activate parachute?
		if ( !m_Shared.InCond( TF_COND_PARACHUTE_ACTIVE ) )
		{
			float flMinParachuteGroundDistance = 300.f;
			// check if I'm falling, high enough off the ground to deploy parachute, and not burning
			if ( flHealthPercent >= flHealthThreshold && !bIsBurning && GetAbsVelocity().z < 0 && GetLocomotionInterface()->IsPotentiallyTraversable( GetAbsOrigin(), GetAbsOrigin() + Vector( 0, 0, -flMinParachuteGroundDistance ), ILocomotion::IMMEDIATELY ) )
			{
				PressJumpButton();
			}
		}
		// should I deactivate parachute?
		else
		{
			float flCancelParachuteDistance = 150.f;
			// if I'm burning or close enough to landing, deactivate the parachute or health less than some threshold
			if ( flHealthPercent < flHealthThreshold || bIsBurning || !GetLocomotionInterface()->IsPotentiallyTraversable( GetAbsOrigin(), GetAbsOrigin() + Vector( 0, 0, -flCancelParachuteDistance ), ILocomotion::IMMEDIATELY ) )
			{
				PressJumpButton();
			}
		}
	}

	// don't use items if we have the flag, since most of them are unusable (unless we're a bomb carrier in MvM)
	if ( HasTheFlag() && !TFGameRules()->IsMannVsMachineMode() )
	{
		return NULL;
	}

	for ( int w=0; w<MAX_WEAPONS; ++w )
	{
		CTFWeaponBase *weapon = ( CTFWeaponBase * )GetWeapon( w );
		if ( !weapon )
			continue;

		// if I have some kind of buff banner - use it!
		if ( weapon->GetWeaponID() == TF_WEAPON_BUFF_ITEM )
		{
			CTFBuffItem *buff = (CTFBuffItem *)weapon;
			if ( buff->IsFull() )
			{
				return new CTFBotUseItem( buff );
			}
		}
		else if ( weapon->GetWeaponID() == TF_WEAPON_LUNCHBOX )
		{
			// if we have an eatable (drink, sandvich, etc) - eat it!
			CTFLunchBox *lunchbox = (CTFLunchBox *)weapon;
			if ( lunchbox->HasAmmo() )
			{
				// scout lunchboxes are also gated by their energy drink meter
				if ( !IsPlayerClass( TF_CLASS_SCOUT ) || m_Shared.GetScoutEnergyDrinkMeter() >= 100 )
				{
					return new CTFBotUseItem( lunchbox );
				}
			}
		}
		else if ( ( weapon->GetWeaponID() == TF_WEAPON_BAT_WOOD ) || ( weapon->GetWeaponID() == TF_WEAPON_BAT_GIFTWRAP ) )
		{
			// sandman or wrap assassin
			if ( GetAmmoCount( TF_AMMO_GRENADES1 ) > 0 )
			{
				const CKnownEntity *threat = GetVisionInterface()->GetPrimaryKnownThreat();
				if ( threat && threat->IsVisibleInFOVNow() )
				{
					// hit a stunball or bauble
					PressAltFireButton();			
				}
			}
		}
	}

	return NULL;
}


//-----------------------------------------------------------------------------------------
// mostly for MvM - pick a random enemy player that is not in their spawn room
CTFPlayer *CTFBot::SelectRandomReachableEnemy( void )
{
	CUtlVector< CTFPlayer * > livePlayerVector;
	CollectPlayers( &livePlayerVector, GetEnemyTeam( GetTeamNumber() ), COLLECT_ONLY_LIVING_PLAYERS );

	// only consider players who have left their spawn
	CUtlVector< CTFPlayer * > playerVector;
	for( int i=0; i<livePlayerVector.Count(); ++i )
	{
		CTFPlayer *player = livePlayerVector[i];
		if ( !PointInRespawnRoom( player, player->WorldSpaceCenter() ) )
		{
			playerVector.AddToTail( player );
		}
	}

	if ( playerVector.Count() > 0 )
	{
		return playerVector[ RandomInt( 0, playerVector.Count()-1 ) ];
	}

	return NULL;
}


//-----------------------------------------------------------------------------------------
// Different sized bots used different lookahead distances
float CTFBot::GetDesiredPathLookAheadRange( void ) const
{
	return tf_bot_path_lookahead_range.GetFloat() * GetModelScale();
}

//-----------------------------------------------------------------------------------------
// Hack to apply idle loop sounds in MvM
void CTFBot::StartIdleSound( void )
{
	StopIdleSound();

	if ( TFGameRules() && !TFGameRules()->IsMannVsMachineMode() )
		return;

	// SHIELD YOUR EYES MIKEB!!!
	if ( IsMiniBoss() )
	{
		const char *pszSoundName = NULL;

		int iClass = GetPlayerClass()->GetClassIndex();
		switch ( iClass )
		{
		case TF_CLASS_HEAVYWEAPONS:
			{
				pszSoundName = "MVM.GiantHeavyLoop";
				break;
			}
		case TF_CLASS_SOLDIER:
			{
				pszSoundName = "MVM.GiantSoldierLoop";
				break;
			}
		case TF_CLASS_DEMOMAN:
			{
				if ( m_mission == MISSION_DESTROY_SENTRIES )
				{
					pszSoundName = "MVM.SentryBusterLoop";
				}
				else
				{
					pszSoundName = "MVM.GiantDemomanLoop";
				}
				break;
			}
		case TF_CLASS_SCOUT:
			{
				pszSoundName = "MVM.GiantScoutLoop";
				break;
			}
		case TF_CLASS_PYRO:
			{
				pszSoundName = "MVM.GiantPyroLoop";
				break;
			}
		}

		if ( pszSoundName )
		{
			CReliableBroadcastRecipientFilter filter;
			CSoundEnvelopeController &controller = CSoundEnvelopeController::GetController();
			m_pIdleSound = controller.SoundCreate( filter, entindex(), pszSoundName );
			controller.Play( m_pIdleSound, 1.0, 100 );
		}
	}
}

//-----------------------------------------------------------------------------------------
void CTFBot::StopIdleSound( void )
{
	if ( m_pIdleSound )
	{
		CSoundEnvelopeController::GetController().SoundDestroy( m_pIdleSound );
		m_pIdleSound = NULL;
	}
}

bool CTFBot::ShouldAutoJump()
{
	if ( !HasAttribute( CTFBot::AUTO_JUMP ) )
		return false;

	if ( !m_autoJumpTimer.HasStarted() )
	{
		m_autoJumpTimer.Start( RandomFloat( m_flAutoJumpMin, m_flAutoJumpMax ) );
		return true;
	}
	else if ( m_autoJumpTimer.IsElapsed() )
	{
		m_autoJumpTimer.Start( RandomFloat( m_flAutoJumpMin, m_flAutoJumpMax ) );
		return true;
	}
	
	return false;
}


void CTFBot::SetFlagTarget( CCaptureFlag* pFlag )
{
	if ( m_hFollowingFlagTarget != pFlag )
	{
		if ( m_hFollowingFlagTarget )
		{
			m_hFollowingFlagTarget->RemoveFollower( this );
		}

		m_hFollowingFlagTarget = pFlag;
		if ( m_hFollowingFlagTarget )
		{
			m_hFollowingFlagTarget->AddFollower( this );
		}
	}
}


int CTFBot::DrawDebugTextOverlays(void)
{
	int offset = tf_bot_debug_tags.GetBool() ? 1 : BaseClass::DrawDebugTextOverlays();

	CUtlString strTags = "Tags : ";
	for( int i=0; i<m_tags.Count(); ++i )
	{
		strTags.Append( m_tags[i] );
		strTags.Append( " " );
	}

	EntityText( offset, strTags.Get(), 0 );
	offset++;

	return offset;
}


void CTFBot::AddEventChangeAttributes( const CTFBot::EventChangeAttributes_t* newEvent )
{
	m_eventChangeAttributes.AddToTail( newEvent );
}


const CTFBot::EventChangeAttributes_t* CTFBot::GetEventChangeAttributes( const char* pszEventName ) const
{
	for ( int i=0; i<m_eventChangeAttributes.Count(); ++i )
	{
		if ( FStrEq( m_eventChangeAttributes[i]->m_eventName, pszEventName ) )
		{
			return m_eventChangeAttributes[i];
		}
	}
	return NULL;
}


void CTFBot::OnEventChangeAttributes( const CTFBot::EventChangeAttributes_t* pEvent )
{
	if ( pEvent )
	{
		SetDifficulty( pEvent->m_skill );

		ClearWeaponRestrictions();
		SetWeaponRestriction( pEvent->m_weaponRestriction );

		SetMission( pEvent->m_mission );

		ClearAllAttributes();
		SetAttribute( pEvent->m_attributeFlags );

		SetMaxVisionRangeOverride( pEvent->m_maxVisionRange );

		if ( TFGameRules()->IsMannVsMachineMode() && GetTeamNumber() != TF_TEAM_PVE_DEFENDERS )
		{
			SetAttribute( CTFBot::BECOME_SPECTATOR_ON_DEATH );
			SetAttribute( CTFBot::RETAIN_BUILDINGS );
		}

		// cache off health value before we clear attribute because ModifyMaxHealth adds new attribute and reset the health
		int nHealth = GetHealth();
		int nMaxHealth = GetMaxHealth();

		// remove any player attributes
		RemovePlayerAttributes( false );
		// and add ones that we want specifically
		FOR_EACH_VEC( pEvent->m_characterAttributes, i )
		{
			const CEconItemAttributeDefinition *pDef = pEvent->m_characterAttributes[i].GetAttributeDefinition();
			if ( pDef )
			{
				Assert( GetAttributeList() );
				GetAttributeList()->SetRuntimeAttributeValue( pDef, pEvent->m_characterAttributes[i].m_value.asFloat );
			}
		}
		NetworkStateChanged();

		// set health back to what it was before we clear bot's attributes
		ModifyMaxHealth( nMaxHealth );
		SetHealth( nHealth );

		// give items to bot before apply attribute changes
		FOR_EACH_VEC( pEvent->m_items, i )
		{
			AddItem( pEvent->m_items[i] );
		}

		// add attributes to equipped items
		FOR_EACH_VEC( pEvent->m_itemsAttributes, i )
		{
			const CTFBot::EventChangeAttributes_t::item_attributes_t& itemAttributes = pEvent->m_itemsAttributes[i];
			CSchemaItemDefHandle itemDef( itemAttributes.m_itemName );
			if ( !itemDef )
			{
				Warning( "Unable to find item %s to update attribute.\n", itemAttributes.m_itemName.Get() ); 
			}

			for ( int iItemSlot = LOADOUT_POSITION_PRIMARY ; iItemSlot < CLASS_LOADOUT_POSITION_COUNT ; iItemSlot++ )
			{
				CEconEntity* pEntity = NULL;
				CEconItemView *pCurItemData = CTFPlayerSharedUtils::GetEconItemViewByLoadoutSlot( this, iItemSlot, &pEntity );
				if ( pCurItemData && itemDef && ( pCurItemData->GetItemDefIndex() == itemDef->GetDefinitionIndex() ) )
				{
					for ( int iAtt=0; iAtt<itemAttributes.m_attributes.Count(); ++iAtt )
					{
						const static_attrib_t& attrib = itemAttributes.m_attributes[iAtt];
						CAttributeList *pAttribList = pCurItemData->GetAttributeList();
						if ( pAttribList )
						{
							pAttribList->SetRuntimeAttributeValue( attrib.GetAttributeDefinition(), attrib.m_value.asFloat );
						}
					}

					if ( pEntity )
					{
						// update model incase we change style
						pEntity->UpdateModelToClass();
					}

					// move on to the next set of attributes
					break;
				}
			} // for each slot
		} // for each set of attributes

		// tags
		ClearTags();
		for( int g=0; g<pEvent->m_tags.Count(); ++g )
		{
			AddTag( pEvent->m_tags[g] );
		}
	}
}


void CTFBot::AddItem( const char* pszItemName, const CEconItemView* pItemData )
{
	CItemSelectionCriteria criteria;
	criteria.SetQuality( AE_USE_SCRIPT_VALUE );
	criteria.BAddCondition( "name", k_EOperator_String_EQ, pszItemName, true );

	int classNum = GetPlayerClass()->GetClassIndex();
	// a caller that already has the exact item passes it in: spawning that directly skips searching the whole item schema by name
	CBaseEntity *pItem = pItemData ? ItemGeneration()->GenerateItemFromScriptData( pItemData, WorldSpaceCenter(), vec3_angle, NULL )
		: ItemGeneration()->GenerateRandomItem( &criteria, WorldSpaceCenter(), vec3_angle, NULL, classNum);
	if ( pItem )
	{
		CTFWeaponBuilder *pBuilder = dynamic_cast<CTFWeaponBuilder *>( pItem );
		if ( pBuilder )
		{
			pBuilder->SetSubType( GetPlayerClass()->GetData()->m_aBuildable[0] );
		}

		CEconItemView *pScriptItem = static_cast< CBaseCombatWeapon * >( pItem )->GetAttributeContainer()->GetItem();

		// If we already have an item in that slot, remove it
		int iClass = GetPlayerClass()->GetClassIndex();
		int iSlot = pScriptItem->GetStaticData()->GetLoadoutSlot( iClass );
		equip_region_mask_t unNewItemRegionMask = pScriptItem->GetItemDefinition() ? pScriptItem->GetItemDefinition()->GetEquipRegionConflictMask() : 0;

		if ( IsWearableSlot( iSlot ) )
		{
			// Remove any wearable that has a conflicting equip_region
			for ( int wbl = GetNumWearables() - 1; wbl >= 0; wbl-- )
			{
				CEconWearable *pWearable = GetWearable( wbl );
				if ( !pWearable )
					continue;

				equip_region_mask_t unWearableRegionMask = 0;
				if ( pWearable->GetAttributeContainer()->GetItem() )
				{
					unWearableRegionMask = pWearable->GetAttributeContainer()->GetItem()->GetItemDefinition()->GetEquipRegionConflictMask();
				}

				if ( unWearableRegionMask & unNewItemRegionMask )
				{
					RemoveWearable( pWearable );
				}
			}
		}
		else
		{
			CBaseEntity	*pEntity = GetEntityForLoadoutSlot( iSlot );
			CBaseCombatWeapon *pWpn = dynamic_cast< CBaseCombatWeapon * >( pEntity );
			CEconWearable *pOldWearable = dynamic_cast< CEconWearable * >( pEntity );
			if ( pWpn )
			{
				Weapon_Detach( pWpn );
				UTIL_Remove( pWpn );
			}
			else if ( pOldWearable )
			{
				RemoveWearable( pOldWearable );
			}
		}

		// Fake global id
		pScriptItem->SetItemID( 1 );

		DispatchSpawn( pItem );

		CEconEntity *pNewItem = assert_cast<CEconEntity*>( pItem );
		if ( pNewItem )
		{
			pNewItem->GiveTo( this );
		}

		PostInventoryApplication();
	}
	else
	{
		if ( pszItemName && pszItemName[0] )
		{
			DevMsg( "CTFBotSpawner::AddItemToBot: Invalid item %s.\n", pszItemName );
		}
	}
}


int CTFBot::GetUberHealthThreshold()
{
	int iUberHealthThreshold = 0;
	CALL_ATTRIB_HOOK_INT( iUberHealthThreshold, bot_medic_uber_health_threshold );
	if ( iUberHealthThreshold > 0 )
	{
		return iUberHealthThreshold;
	}

	return 50;
}


float CTFBot::GetUberDeployDelayDuration()
{
	float flDelayUberDuration = 0;
	CALL_ATTRIB_HOOK_INT( flDelayUberDuration, bot_medic_uber_deploy_delay_duration );
	if ( flDelayUberDuration > 0 )
	{
		return flDelayUberDuration;
	}
	
	return -1.f;
}

//-----------------------------------------------------------------------------
#define BOT_CHAT_SECONDS_PER_CHARACTER		0.15f // The amount of seconds each word in a message adds to how long it actually takes the bot to send the message, to simulate actual typing delay.
//-----------------------------------------------------------------------------
void CTFBot::Say( const char *pszMessage )
{
	if ( !pszMessage || !*pszMessage )
		return;

	// We can't chat. It's disabled.
	if ( !tf_bot_chat_allow.GetBool() )
		return;

	// Robots in MVM will not use chat for obvious reasons.
	// But you can enable them to have this ability via cvar. Just beware.
	if ( TFGameRules()->IsMannVsMachineMode() && GetTeamNumber() == TF_TEAM_PVE_INVADERS )
		if ( !tf_bot_chat_allow_mvmrobots.GetBool() )
		    return;

	QueuedChatMessage_t message;
	message.m_message = pszMessage;
	message.m_bTeamOnly = false;

	bool bQueueWasEmpty = ( m_queuedChatMessages.Count() == 0 );
	m_queuedChatMessages.AddToTail( message );

	if ( bQueueWasEmpty )
	{
		float flTypingDelay = Q_strlen( pszMessage ) * BOT_CHAT_SECONDS_PER_CHARACTER;
		SetContextThink( &CTFBot::DeliverQueuedChatMessage, gpGlobals->curtime + flTypingDelay, "BotChatDelay" );
	}
}

//-----------------------------------------------------------------------------
void CTFBot::SayTeam( const char *pszMessage )
{
	if ( !pszMessage || !*pszMessage )
		return;

	// We can't chat. It's disabled.
	if ( !tf_bot_chat_allow.GetBool() )
		return;

	// Robots in MVM will not use chat for obvious reasons.
	// But you can enable them to have this ability via cvar. Just beware.
	if ( TFGameRules()->IsMannVsMachineMode() && GetTeamNumber() == TF_TEAM_PVE_INVADERS )
		if ( !tf_bot_chat_allow_mvmrobots.GetBool() )
		    return;

	QueuedChatMessage_t message;
	message.m_message = pszMessage;
	message.m_bTeamOnly = true;

	bool bQueueWasEmpty = ( m_queuedChatMessages.Count() == 0 );
	m_queuedChatMessages.AddToTail( message );

	if ( bQueueWasEmpty )
	{
		float flTypingDelay = Q_strlen( pszMessage ) * BOT_CHAT_SECONDS_PER_CHARACTER;
		SetContextThink( &CTFBot::DeliverQueuedChatMessage, gpGlobals->curtime + flTypingDelay, "BotChatDelay" );
	}
}

//-----------------------------------------------------------------------------
// Randomly remove 1-3 characters from a bot chat message to simulate a typo
//-----------------------------------------------------------------------------
static void ApplyTypoToMessage( CUtlString &message, float flAnger )
{
	if ( !tf_bot_chat_allow_typo.GetBool() )
		return;

	// Our chance to have a typo is based on our anger.
    if ( RandomFloat( 0.0f, 1.0f ) > 0.10f * flAnger )
		return;

	int len = message.Length();
	if ( len < 4 ) // Don't butcher short messages
		return;

	int nToRemove = RandomInt( 1, 3 );
	nToRemove = Min( nToRemove, len - 2 ); // Always leave at least 2 characters

	char szBuffer[512];
	Q_strncpy( szBuffer, message.Get(), sizeof( szBuffer ) );

	for ( int i = 0; i < nToRemove; ++i )
	{
		int currentLen = Q_strlen( szBuffer );
		if ( currentLen < 3 )
			break;

		// Pick a random character to remove
		int idx = RandomInt( 1, currentLen - 2 );

		// Shift everything left
		for ( int j = idx; j < currentLen; ++j )
		{
			szBuffer[j] = szBuffer[j + 1];
		}
	}

	message = szBuffer;
}

//-----------------------------------------------------------------------------
void CTFBot::DeliverQueuedChatMessage( void )
{
	if ( m_queuedChatMessages.Count() == 0 )
		return;

	QueuedChatMessage_t message = m_queuedChatMessages[0];
	m_queuedChatMessages.Remove( 0 );

	ApplyTypoToMessage( message.m_message, m_flAnger );

    char szBotName[128];
	Q_snprintf( szBotName, sizeof( szBotName ), "[BOT] %s", GetPlayerName() ); // Bot tag beside name in chat message

	CReliableBroadcastRecipientFilter filter;
	if ( message.m_bTeamOnly )
	{
		filter.AddRecipientsByTeam( GetTeam() );
		UTIL_SayText2Filter( filter, this, true, "TF_Chat_Team", szBotName, message.m_message.Get() );
	}
	else
	{
		UTIL_SayText2Filter( filter, this, true, "TF_Chat_All", szBotName, message.m_message.Get() );
	}

	if ( m_queuedChatMessages.Count() > 0 )
	{
		float flTypingDelay = Q_strlen( m_queuedChatMessages[0].m_message.Get() ) * BOT_CHAT_SECONDS_PER_CHARACTER;
		SetContextThink( &CTFBot::DeliverQueuedChatMessage, gpGlobals->curtime + flTypingDelay, "BotChatDelay" );
	}
}

//-----------------------------------------------------------------------------
float CTFBot::GetChatMessageChance( void ) const
{
	float flChance = tf_bot_chat_chance.GetFloat();

	if ( tf_bot_chat_chance_bybotcount.GetBool() )
	{
		int nBots = 0;

		for ( int i = 1; i <= gpGlobals->maxClients; ++i )
		{
			CBasePlayer *pPlayer = UTIL_PlayerByIndex( i );
			if ( !pPlayer || !pPlayer->IsConnected() )
				continue;

			CTFBot *pBot = ToTFBot( pPlayer );
			if ( !pBot )
				continue;

			// Exclude MvM robots
			if ( TFGameRules()->IsMannVsMachineMode() && pBot->GetTeamNumber() == TF_TEAM_PVE_INVADERS )
				continue;

			++nBots;
		}

        if ( nBots > 1 )
        {
	        flChance -= (nBots - 1) * tf_bot_chat_chance_bybotcount_percentage.GetFloat();
        }
	}

	// Never go below 5% or above 100%
	if ( flChance < 0.05f )
		flChance = 0.05f;
	else if ( flChance > 1.0f )
		flChance = 1.0f;

	return flChance;
}

//-----------------------------------------------------------------------------
const char *CTFBot::GetRandomDeathMessage( CBaseEntity *pKiller )
{
	// Chance we will even send our message
	if ( RandomFloat( 0.0f, 1.0f ) > GetChatMessageChance() )
		return "";

	static CUtlVector< CUtlString > deathMessages;

	LoadScript( "scripts/bot/bot_deathmsgs.txt", deathMessages, pKiller, this, NULL, this );

	if ( deathMessages.Count() == 0 )
		return "NULL! MSG FILE EMPTY!";

	static const char *pszDeathByPlayerTag = "[deathbyplayer]";
	static const int   nDeathByPlayerTagLen = Q_strlen( pszDeathByPlayerTag );

	static const char *pszDeathBySelfTag = "[deathbyself]";
	static const int   nDeathBySelfTagLen = Q_strlen( pszDeathBySelfTag );

	static CUtlVector< CUtlString > eligibleMessages;
	eligibleMessages.RemoveAll();

	const bool bKilledBySelf   = ( pKiller == this );
	const bool bKilledByPlayer = ( pKiller && pKiller->IsPlayer() && !bKilledBySelf );

	for ( int i = 0; i < deathMessages.Count(); ++i )
	{
		const char *pszLine = deathMessages[i].Get();

		// Lines that start with [deathbyplayer] are only used when a player killed us
		if ( !Q_strnicmp( pszLine, pszDeathByPlayerTag, nDeathByPlayerTagLen ) )
		{
			if ( !bKilledByPlayer )
				continue;

			pszLine += nDeathByPlayerTagLen;
			while ( *pszLine == ' ' )
				++pszLine;
		}
		// Lines that start with [deathbyself] are only used when ourselves killed us
		else if ( !Q_strnicmp( pszLine, pszDeathBySelfTag, nDeathBySelfTagLen ) )
		{
			if ( !bKilledBySelf )
				continue;

			pszLine += nDeathBySelfTagLen;
			while ( *pszLine == ' ' )
				++pszLine;
		}

		eligibleMessages.AddToTail( pszLine );
	}

	if ( eligibleMessages.Count() == 0 )
		return "";

	int RandMsg = RandomInt( 0, eligibleMessages.Count() - 1 );
	return eligibleMessages[ RandMsg ].Get();
}

//-----------------------------------------------------------------------------
const char *CTFBot::GetRandomCritDeathMessage( CBaseEntity *pKiller )
{
	// Chance we will even send our message
    if ( RandomFloat( 0.0f, 1.0f ) > GetChatMessageChance() )
        return "";

	static CUtlVector< CUtlString > deathMessages;

	LoadScript( "scripts/bot/bot_deathmsgs_crit.txt", deathMessages, pKiller, this, NULL, this );

	if ( deathMessages.Count() == 0 )
		return "NULL! MSG FILE EMPTY!";

	static const char *pszRandCritTag = "[deathbyrandomcrit]";
	static const int   nRandCritTagLen = Q_strlen( pszRandCritTag );

	static const char *pszDeathByPlayerTag = "[deathbyplayer]";
	static const int   nDeathByPlayerTagLen = Q_strlen( pszDeathByPlayerTag );

	static const char *pszDeathBySelfTag = "[deathbyself]";
	static const int   nDeathBySelfTagLen = Q_strlen( pszDeathBySelfTag );

	static const char *pszBackstabTag = "[deathbybackstab]";
	static const int   nBackstabTagLen = Q_strlen( pszBackstabTag );

	static const char *pszHeadshotTag = "[deathbyheadshot]";
	static const int   nHeadshotTagLen = Q_strlen( pszHeadshotTag );

	static CUtlVector< CUtlString > eligibleMessages;
	eligibleMessages.RemoveAll();

	const bool bKilledBySelf   = ( pKiller == this );
	const bool bKilledByPlayer = ( pKiller && pKiller->IsPlayer() && !bKilledBySelf );
	const bool bBackstab       = ( m_iDamageCustom == TF_DMG_CUSTOM_BACKSTAB );
	const bool bHeadshot       = ( m_iDamageCustom == TF_DMG_CUSTOM_HEADSHOT );

	for ( int i = 0; i < deathMessages.Count(); ++i )
	{
		const char *pszLine = deathMessages[i].Get();

		// Lines that start with [deathbyrandomcrit] are only used when we died via random crits
		if ( !Q_strnicmp( pszLine, pszRandCritTag, nRandCritTagLen ) )
		{
			if ( !WasKilledByRandomCrit() )
				continue;

			pszLine += nRandCritTagLen;
			while ( *pszLine == ' ' )
				++pszLine;
		}
		// Lines that start with [deathbyplayer] are only used when a player killed us
		else if ( !Q_strnicmp( pszLine, pszDeathByPlayerTag, nDeathByPlayerTagLen ) )
		{
			if ( !bKilledByPlayer )
				continue;

			pszLine += nDeathByPlayerTagLen;
			while ( *pszLine == ' ' )
				++pszLine;
		}
		// Lines that start with [deathbyself] are only used when ourselves killed us
		else if ( !Q_strnicmp( pszLine, pszDeathBySelfTag, nDeathBySelfTagLen ) )
		{
			if ( !bKilledBySelf )
				continue;

			pszLine += nDeathBySelfTagLen;
			while ( *pszLine == ' ' )
				++pszLine;
		}
		// Lines that start with [deathbybackstab] are only used when we died via backstab
		else if ( !Q_strnicmp( pszLine, pszBackstabTag, nBackstabTagLen ) )
		{
			if ( !bBackstab )
				continue;

			pszLine += nBackstabTagLen;
			while ( *pszLine == ' ' )
				++pszLine;
		}
		// Lines that start with [deathbyheadshot] are only used when we died via headshot
		else if ( !Q_strnicmp( pszLine, pszHeadshotTag, nHeadshotTagLen ) )
		{
			if ( !bHeadshot )
				continue;

			pszLine += nHeadshotTagLen;
			while ( *pszLine == ' ' )
				++pszLine;
		}

		eligibleMessages.AddToTail( pszLine );
	}

	if ( eligibleMessages.Count() == 0 )
		return "";

	int RandMsg = RandomInt( 0, eligibleMessages.Count() - 1 );
	return eligibleMessages[ RandMsg ].Get();
}

//-----------------------------------------------------------------------------
const char *CTFBot::GetRandomKillMessage( CBaseEntity *pVictim )
{
	// Chance we will even send our message
    if ( RandomFloat( 0.0f, 1.0f ) > GetChatMessageChance() )
        return "";

	static CUtlVector< CUtlString > killMessages;

    LoadScript( "scripts/bot/bot_killmsgs.txt", killMessages, this, pVictim, NULL, this );

	if ( killMessages.Count() == 0 )
		return "NULL! MSG FILE EMPTY!";

	int RandMsg = RandomInt( 0, killMessages.Count() - 1 );
	return killMessages[ RandMsg ].Get();
}

//-----------------------------------------------------------------------------
const char *CTFBot::GetRandomPraiseMessage( CBaseEntity *pTeammate )
{
	// Bots always tell well performing teammates they're doing good
	//
	// 20% chance we will even send our message
    //if ( RandomFloat( 0.0f, 1.0f ) > 0.20f )
    //    return "";

	static CUtlVector< CUtlString > praiseMessages;

	LoadScript( "scripts/bot/bot_praisemsgs.txt", praiseMessages, NULL, NULL, pTeammate, this );

	if ( praiseMessages.Count() == 0 )
		return "NULL! MSG FILE EMPTY!";

	int RandMsg = RandomInt( 0, praiseMessages.Count() - 1 );
	return praiseMessages[ RandMsg ].Get();
}

//-----------------------------------------------------------------------------
const char *CTFBot::GetRandomInsultMessage( CBaseEntity *pHatedPlayer )
{
    if ( RandomFloat( 0.0f, 1.0f ) > GetChatMessageChance() )
        return "";

    static CUtlVector< CUtlString > insultMessages;

    LoadScript( "scripts/bot/bot_insultmsgs.txt", insultMessages, NULL, NULL, NULL, this );

    if ( insultMessages.Count() == 0 )
        return "";

    static const char *pszAnger80Tag = "[80%_anger]";
    static const int   nAnger80TagLen = Q_strlen( pszAnger80Tag );
    static const char *pszCockyTag = "[cocky]";
    static const int   nCockyTagLen = Q_strlen( pszCockyTag );

    static CUtlVector< CUtlString > eligible;
    eligible.RemoveAll();

    bool bUseAnger80 = ( m_flAnger >= 0.80f );
    bool bUseCocky   = ( m_flCockiness >= 0.60f && m_flAnger < 0.60f );
    bool bHasHated   = ( m_hatedPlayers.Count() > 0 );

    for ( int i = 0; i < insultMessages.Count(); ++i )
    {
        const char *pszLine = insultMessages[i].Get();

        // Skip lines that require a hated player when we have none
        if ( Q_stristr( pszLine, "[hatedplayer]" ) && !bHasHated )
            continue;

        if ( !Q_strnicmp( pszLine, pszAnger80Tag, nAnger80TagLen ) )
        {
            if ( !bUseAnger80 ) continue;
            pszLine += nAnger80TagLen;
            while ( *pszLine == ' ' ) ++pszLine;
        }
        else if ( !Q_strnicmp( pszLine, pszCockyTag, nCockyTagLen ) )
        {
            if ( !bUseCocky ) continue;
            pszLine += nCockyTagLen;
            while ( *pszLine == ' ' ) ++pszLine;
        }

        eligible.AddToTail( pszLine );
    }

    if ( eligible.Count() == 0 )
        return "";

    static CUtlString s_Result;
	s_Result = eligible[ RandomInt( 0, eligible.Count()-1 ) ];

    // Replace [hatedplayer] with our currently hated players, randomly chooses one of multiple.
	// Will not use lines with [hatedplayer] if we have no hated player.
    if ( Q_stristr( s_Result.Get(), "[hatedplayer]" ) && bHasHated )
	{
		CTFPlayer *pTarget = NULL;
		if ( pHatedPlayer && pHatedPlayer->IsPlayer() )
			pTarget = ToTFPlayer( pHatedPlayer );
		else
			pTarget = m_hatedPlayers[ RandomInt( 0, m_hatedPlayers.Count()-1 ) ].m_hPlayer;

		if ( pTarget )
		{
			char szTemp[512];
			Q_StrSubst( s_Result.Get(), "[hatedplayer]", pTarget->GetPlayerName(), szTemp, sizeof(szTemp) );
			s_Result = szTemp;
		}
	}

    return s_Result.Get();
}

//-----------------------------------------------------------------------------
const char *CTFBot::GetRandomRageQuitMessage( void )
{
	// Always send a ragequit message
	static CUtlVector< CUtlString > rageQuitMessages;

	LoadScript( "scripts/bot/bot_ragequitmsgs.txt", rageQuitMessages, NULL, NULL, NULL, this );

	if ( rageQuitMessages.Count() == 0 )
		return "gg";

    static CUtlString s_Result;
	s_Result = rageQuitMessages[ RandomInt( 0, rageQuitMessages.Count() - 1 ) ];
	return s_Result.Get();
}

//-----------------------------------------------------------------------------
void CTFBot::UpdateEmotions()
{
    if ( IsAlive() && gpGlobals->curtime - m_flLastEmotionThink >= 1.0f )
    {
        m_flLastEmotionThink = gpGlobals->curtime;

        bool bDominatingSomeone = false;
		bool bIsBeingDominated  = false;

        for ( int i = 1; i <= gpGlobals->maxClients; ++i )
        {
            CTFPlayer *pPlayer = ToTFPlayer( UTIL_PlayerByIndex( i ) );
            if ( !pPlayer || pPlayer == this )
                continue;

            // Am I dominating this player?
            if ( m_Shared.IsPlayerDominated( pPlayer->entindex() ) )
            {
                bDominatingSomeone = true;
            }

            // Is this player dominating me?
			if ( m_Shared.IsPlayerDominatingMe( pPlayer->entindex() ) )
		    {
		    	bIsBeingDominated = true;
		    }
        }

        if ( bIsBeingDominated )
        {
	        m_flAnger = Min( 1.0f, m_flAnger + 0.02f );
      	}

	    // Dominating someone, anger falls, cockiness rises
       	if ( bDominatingSomeone )
       	{
        	m_flAnger     = Max( 0.0f, m_flAnger - 0.02f );
		    m_flCockiness = Min( 1.0f, m_flCockiness + 0.02f );
	    }

    	// 100% cockiness forces anger down hard
	    if ( m_flCockiness >= 1.0f )
	    	m_flAnger = Max( 0.0f, m_flAnger - 0.50f );

        bool bHealed = false;
        for ( int i = 0; i < m_Shared.GetNumHealers(); ++i )
        {
            if ( !m_Shared.HealerIsDispenser( i ) )
            {
                bHealed = true;
                break;
            }
        }

        if ( bHealed )
        {
            m_flCockiness = Min( 1.0f, m_flCockiness + 0.02f );
        }
    }

    // Ragequit check
    if ( m_bIsRageQuitting )
    {
	    if ( m_rageQuitDelayTimer.IsElapsed() )
	    {
	    	//if ( gpGlobals->curtime - s_flLastBotAddTime >= 3.0f )
	    	//{
	    	//	engine->ServerCommand( "tf_bot_add 1\n" );
	    	//	s_flLastBotAddTime = gpGlobals->curtime;
	    	//}

			// Make our bot leave
    		engine->ServerCommand( UTIL_VarArgs( "kickid %d\n", GetUserID() ) );
			m_rageQuitDelayTimer.Start( 3.0f );
    	}
	    return;
    }

    if ( m_flAnger >= 1.0f )
    {
	    if ( !m_highAngerTimer.HasStarted() )
	    	m_highAngerTimer.Start( 40.0f );

	    if ( m_highAngerTimer.IsElapsed() )
	    {
	    	// 1. Send the ragequit message first
	    	const char *pszMsg = GetRandomRageQuitMessage();
	    	if ( pszMsg && *pszMsg )
		    	Say( pszMsg );

	    	m_bIsRageQuitting = true;
	    	m_rageQuitDelayTimer.Start( 3.0f );

	    	// Optional but recommended: force-stop current path & fire
	        if ( GetLocomotionInterface() )
		    	GetLocomotionInterface()->Stop();
		    SetAttribute( SUPPRESS_FIRE );
	    }
    }
    else
    {
	   m_highAngerTimer.Invalidate();
    }
    // Insult timer (angry or cocky)
    if ( ( m_flAnger >= 0.60f || m_flCockiness >= 0.60f ) && 
         ( !m_insultTimer.HasStarted() || m_insultTimer.IsElapsed() ) )
    {
        // Random send between 40 seconds and 3 minutes
        float flDelay = RandomFloat( 40.0f, 180.0f );
        m_insultTimer.Start( flDelay );

        CBaseEntity *pTarget = NULL;
        if ( m_hatedPlayers.Count() > 0 )
            pTarget = m_hatedPlayers[ RandomInt( 0, m_hatedPlayers.Count()-1 ) ].m_hPlayer;

        const char *pszInsult = GetRandomInsultMessage( pTarget );
        if ( pszInsult && *pszInsult )
            Say( pszInsult );
    }
}

//-----------------------------------------------------------------------------
CON_COMMAND_F( tf_bot_print_info, "Print the name, anger, cockiness and hated players of every TFBot currently in the game.", FCVAR_GAMEDLL )
{
	if ( !UTIL_IsCommandIssuedByServerAdmin() )
		return;

	Msg( "\n===== TFBot Information =====\n" );

	int nBots = 0;

	for ( int i = 1; i <= gpGlobals->maxClients; ++i )
	{
		CBasePlayer *pPlayer = UTIL_PlayerByIndex( i );
		if ( !pPlayer || !pPlayer->IsConnected() )
			continue;

		CTFBot *pBot = ToTFBot( pPlayer );
		if ( !pBot )
			continue;

		// Build the entire line for this bot in one buffer
		char szLine[512];
		Q_snprintf( szLine, sizeof(szLine),
			"%-32s  Anger: %5.1f%%   Cockiness: %5.1f%%\n",
			pBot->GetPlayerName(),
			pBot->m_flAnger * 100.0f,
			pBot->m_flCockiness * 100.0f );

		// Append hated list
		if ( pBot->m_hatedPlayers.Count() > 0 )
		{
			Q_strncat( szLine, "    Hated: ", sizeof(szLine) );

			for ( int h = 0; h < pBot->m_hatedPlayers.Count(); ++h )
			{
				CTFPlayer *pHated = pBot->m_hatedPlayers[h].m_hPlayer;
				if ( !pHated )
					continue;

				char szEntry[128];
				Q_snprintf( szEntry, sizeof(szEntry), "%s (D:%d K:%d)%s",
					pHated->GetPlayerName(),
					pBot->m_hatedPlayers[h].m_nDeathsToThem,
					pBot->m_hatedPlayers[h].m_nKillsOnThem,
					(h < pBot->m_hatedPlayers.Count() - 1) ? ", " : "" );

				Q_strncat( szLine, szEntry, sizeof(szLine) );
			}
			Q_strncat( szLine, "\n", sizeof(szLine) );
		}
		else
		{
			Q_strncat( szLine, "    Hated: (none)\n", sizeof(szLine) );
		}

		Msg( "%s", szLine );

		++nBots;
	}

	if ( nBots == 0 )
	{
		Msg( "No TFBots found.\n" );
	}
	//else
	//{
	//	Msg( "===========================\n(%d bots)\n\n", nBots );
	//}
}