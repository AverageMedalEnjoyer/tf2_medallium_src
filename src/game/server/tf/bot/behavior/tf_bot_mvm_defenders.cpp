//========= Copyright Valve Corporation, All rights reserved. ============//
// tf_bot_mvm_defenders.cpp

#include "cbase.h"
#include "nav_mesh.h"
#include "tf_gamerules.h"
#ifdef CLIENT_DLL
    #include "c_tf_objective_resource.h"
#else
    #include "tf_objective_resource.h"
#endif
#include "bot/tf_bot.h"
#include "tf_bot_mvm_defenders.h"
#include "entity_capture_flag.h"
#include "player_vs_environment/tf_upgrades.h"
#include "tf_upgrades_shared.h"
#include "econ_item_system.h"
#include "entity_currencypack.h"

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
bool IsPointInsideInvaderSpawnRoom( const Vector &pos )
{
	for ( CBaseEntity *pEnt = gEntList.FindEntityByClassname( NULL, "func_respawnroom" );
		  pEnt;
		  pEnt = gEntList.FindEntityByClassname( pEnt, "func_respawnroom" ) )
	{
		if ( pEnt->GetTeamNumber() != TF_TEAM_PVE_INVADERS )
			continue;

		Vector mins, maxs;
		pEnt->CollisionProp()->WorldSpaceAABB( &mins, &maxs );
		mins -= Vector( 48.0f, 48.0f, 24.0f );
		maxs += Vector( 48.0f, 48.0f, 24.0f );

		if ( pos.x >= mins.x && pos.x <= maxs.x &&
			 pos.y >= mins.y && pos.y <= maxs.y &&
			 pos.z >= mins.z && pos.z <= maxs.z )
		{
			return true;
		}
	}
	return false;
}
//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
bool IsNavAreaInsideInvaderSpawnRoom( CNavArea *area )
{
	if ( !area )
		return true;

	CTFNavArea *pTFArea = (CTFNavArea *)area;
	if ( !pTFArea )
		return false;

	return pTFArea->HasAttributeTF( TF_NAV_SPAWN_ROOM_BLUE ) ||
		   pTFArea->HasAttributeTF( TF_NAV_SPAWN_ROOM_RED );
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
static bool TryCollectCurrency( CTFBot *me, PathFollower &path, CountdownTimer &repathTimer )
{
	// Only for Scouts
	if ( !me->IsPlayerClass( TF_CLASS_SCOUT ) )
		return false;

	CCurrencyPack *pClosestPack = NULL;
	float flMinDistSqr = FLT_MAX;

	for ( int i = 0; i < ICurrencyPackAutoList::AutoList().Count(); ++i )
	{
		CCurrencyPack *pPack = static_cast< CCurrencyPack * >( ICurrencyPackAutoList::AutoList()[i] );
		if ( pPack->IsClaimed() || pPack->IsEffectActive( EF_NODRAW ) || IsPointInsideInvaderSpawnRoom( pPack->GetAbsOrigin() ) )
			continue;

		float flDistSqr = ( pPack->GetAbsOrigin() - me->GetAbsOrigin() ).LengthSqr();
		if ( flDistSqr < flMinDistSqr )
		{
			flMinDistSqr = flDistSqr;
			pClosestPack = pPack;
		}
	}

	if ( !pClosestPack )
		return false;

	if ( repathTimer.IsElapsed() )
	{
		CTFBotPathCost cost( me, DEFAULT_ROUTE );
		if ( !path.Compute( me, pClosestPack->WorldSpaceCenter(), cost, 0.0f, false ) )
		{
			path.Invalidate();
		}
		repathTimer.Start( 0.5f );
	}

	if ( !path.IsValid() )
		return false;

	me->EquipBestWeaponForThreat( me->GetVisionInterface()->GetPrimaryKnownThreat() );
	path.Update( me );
	return true;
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
static bool IsPointInsideEntityBounds( const Vector &pos, CBaseEntity *pEnt )
{
	if ( !pEnt )
		return false;

	Vector mins, maxs;
	pEnt->CollisionProp()->WorldSpaceAABB( &mins, &maxs );

	mins.x -= 8.0f;  mins.y -= 8.0f;  mins.z -= 72.0f;
	maxs.x += 8.0f;  maxs.y += 8.0f;  maxs.z += 24.0f;

	return ( pos.x >= mins.x && pos.x <= maxs.x &&
			 pos.y >= mins.y && pos.y <= maxs.y &&
			 pos.z >= mins.z && pos.z <= maxs.z );
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
static bool SelectUpgradeStationGoal( CBaseEntity *pStation, Vector &outGoal )
{
	if ( !pStation )
		return false;

	Vector mins, maxs;
	pStation->CollisionProp()->WorldSpaceAABB( &mins, &maxs );

	Vector center = ( mins + maxs ) * 0.5f;

	CNavArea *pArea = TheNavMesh->GetNearestNavArea( center, false, 256.0f, false, true, TEAM_ANY );
	if ( pArea )
	{
		Vector areaCenter = pArea->GetCenter();
		areaCenter.x = clamp( areaCenter.x, mins.x + 16.0f, maxs.x - 16.0f );
		areaCenter.y = clamp( areaCenter.y, mins.y + 16.0f, maxs.y - 16.0f );
		outGoal = areaCenter;
		return true;
	}

	// Fallback: Randomly try spots inside the upgrade stations until we find a nearby nav area
	for ( int i = 0; i < 24; ++i )
	{
		Vector sample(
			RandomFloat( mins.x + 16.0f, maxs.x - 16.0f ),
			RandomFloat( mins.y + 16.0f, maxs.y - 16.0f ),
			center.z );

		pArea = TheNavMesh->GetNearestNavArea( sample, false, 128.0f, false, true, TEAM_ANY );
		if ( !pArea )
			continue;

		outGoal = pArea->GetCenter();
		outGoal.x = clamp( outGoal.x, mins.x + 8.0f, maxs.x - 8.0f );
		outGoal.y = clamp( outGoal.y, mins.y + 8.0f, maxs.y - 8.0f );
		return true;
	}

	// Fallback, hopefuly won't be used.
	outGoal = center;
	return true;
}

struct AffordableUpgrade_t
{
	int m_iSlot;
	int m_iUpgrade;
};

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
// Canteens are left out because the bots don't know how to use them.
static void CollectAffordableUpgrades( CTFBot *me, CUtlVector< AffordableUpgrade_t > *pUpgrades )
{
	if ( !TFGameRules() || !g_hUpgradeEntity.Get() )
		return;

	const int nClass = me->GetPlayerClass()->GetClassIndex();

	for ( int iUpgrade = 0; iUpgrade < g_MannVsMachineUpgrades.m_Upgrades.Count(); ++iUpgrade )
	{
		CMannVsMachineUpgrades &upgrade = g_MannVsMachineUpgrades.m_Upgrades[ iUpgrade ];
		if ( upgrade.nUIGroup == UIGROUP_POWERUPBOTTLE )
			continue;

		CEconItemAttributeDefinition *pAttribDef = ItemSystem()->GetStaticDataForAttributeByName( upgrade.szAttrib );
		if ( !pAttribDef )
			continue;

		const bool bIsPlayerUpgrade = ( upgrade.nUIGroup == UIGROUP_UPGRADE_ATTACHED_TO_PLAYER );
		const int iFirstSlot = bIsPlayerUpgrade ? LOADOUT_POSITION_INVALID : LOADOUT_POSITION_PRIMARY;
		const int iLastSlot = bIsPlayerUpgrade ? LOADOUT_POSITION_INVALID : LOADOUT_POSITION_MELEE;

		for ( int iSlot = iFirstSlot; iSlot <= iLastSlot; ++iSlot )
		{
			if ( !TFGameRules()->CanUpgradeWithAttrib( me, iSlot, pAttribDef->GetDefinitionIndex(), &upgrade ) )
				continue;

			const int nCost = TFGameRules()->GetCostForUpgrade( &upgrade, iSlot, nClass, me );
			if ( nCost <= 0 || me->GetCurrency() < nCost )
				continue;

			if ( TFGameRules()->GetUpgradeTier( iUpgrade ) && !TFGameRules()->IsUpgradeTierEnabled( me, iSlot, iUpgrade ) )
				continue;

			int nCurrentStep = 0;
			bool bOverCap = false;
			const int nMaxSteps = GetUpgradeStepData( me, iSlot, iUpgrade, nCurrentStep, bOverCap );
			if ( bOverCap || nCurrentStep >= nMaxSteps )
				continue;

			AffordableUpgrade_t affordable = { iSlot, iUpgrade };
			pUpgrades->AddToTail( affordable );
		}
	}
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
static bool IsReadyForWave( CTFBot *me )
{
	return TFGameRules()->UsePlayerReadyStatusMode() && TFGameRules()->IsPlayerReady( me->entindex() );
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
static void ReadyForWave( CTFBot *me )
{
	if ( TFGameRules()->UsePlayerReadyStatusMode() && !IsReadyForWave( me ) )
	{
		TFGameRules()->PlayerReadyStatus_UpdatePlayerState( me, true );
	}
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
static CBaseEntity *GetTank( void )
{
	return gEntList.FindEntityByClassname( NULL, "tank_boss" );
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
CTFBotMVMDefender::CTFBotMVMDefender( void )
{
	m_bHasGoal = false;
	m_goalPos  = vec3_origin;
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
bool CTFBotMVMDefender::IsPossible( CTFBot *me )
{
	if ( !TFGameRules() || !TFGameRules()->IsMannVsMachineMode() )
		return false;

	if ( me->GetTeamNumber() != TF_TEAM_PVE_DEFENDERS )
		return false;

	return true;
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
bool CTFBotMVMDefender::IsInvalidSpawnRoomArea( CNavArea *area ) const
{
	return IsNavAreaInsideInvaderSpawnRoom( area );
}
//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
bool CTFBotMVMDefender::SelectWanderGoal( CTFBot *me )
{
	CUtlVector< CBaseEntity * > rooms;

	for ( CBaseEntity *pEnt = gEntList.FindEntityByClassname( NULL, "func_respawnroom" );
		  pEnt;
		  pEnt = gEntList.FindEntityByClassname( pEnt, "func_respawnroom" ) )
	{
		if ( pEnt->GetTeamNumber() == TF_TEAM_PVE_INVADERS )
			rooms.AddToTail( pEnt );
	}

	if ( rooms.Count() == 0 )
	{
		m_bHasGoal = false;
		return false;
	}

	for ( int i = rooms.Count() - 1; i > 0; --i )
	{
		int nSwap = RandomInt( 0, i );
		V_swap( rooms[i], rooms[nSwap] );
	}

	const float flMinRadius      = 350.0f;
	const float flMaxRadius      = 1250.0f;
	const int   kAttemptsPerRoom = 32;
	const int   kMaxCandidates   = 100;

	CUtlVector< CNavArea * > candidates;

	for ( int r = 0; r < rooms.Count() && candidates.Count() < kMaxCandidates; ++r )
	{
		CBaseEntity *pRoom = rooms[r];
		if ( !pRoom )
			continue;

		Vector roomCenter = pRoom->WorldSpaceCenter();

		for ( int attempt = 0; attempt < kAttemptsPerRoom; ++attempt )
		{
			float angle = RandomFloat( 0.0f, 6.2831853f );
			float dist  = RandomFloat( flMinRadius, flMaxRadius );
			Vector offset( cosf( angle ) * dist, sinf( angle ) * dist, 0.0f );
			Vector sample = roomCenter + offset;

			CNavArea *pArea = TheNavMesh->GetNearestNavArea( sample,
															 false, 800.0f, false, true, TEAM_ANY );
			if ( !pArea )
				continue;

			if ( IsInvalidSpawnRoomArea( pArea ) )
				continue;

			Vector mins, maxs;
			pRoom->CollisionProp()->WorldSpaceAABB( &mins, &maxs );
			mins -= Vector( 72.0f, 72.0f, 40.0f );
			maxs += Vector( 72.0f, 72.0f, 40.0f );

			Vector areaCenter = pArea->GetCenter();
			if ( areaCenter.x >= mins.x && areaCenter.x <= maxs.x &&
				 areaCenter.y >= mins.y && areaCenter.y <= maxs.y &&
				 areaCenter.z >= mins.z && areaCenter.z <= maxs.z )
			{
				continue;
			}

			if ( candidates.HasElement( pArea ) )
				continue;

			candidates.AddToTail( pArea );
			if ( candidates.Count() >= kMaxCandidates )
				break;
		}
	}

	if ( candidates.Count() == 0 )
	{
		m_bHasGoal = false;
		return false;
	}

	CNavArea *pChosen = candidates[ RandomInt( 0, candidates.Count() - 1 ) ];
	m_goalPos = pChosen->GetCenter();
	m_bHasGoal = true;
	return true;
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
void CTFBotMVMDefender::ComputePathToGoal( CTFBot *me )
{
	if ( !m_bHasGoal )
		return;

	CTFBotPathCost cost( me, FASTEST_ROUTE );
	m_path.Compute( me, m_goalPos, cost, 0.0f, true );
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
ActionResult< CTFBot > CTFBotMVMDefender::OnStart( CTFBot *me, Action< CTFBot > *priorAction )
{
	if ( !TFGameRules() || !TFGameRules()->IsMannVsMachineMode() )
		return Done( "Not in MVM." );

	if ( me->GetTeamNumber() != TF_TEAM_PVE_DEFENDERS )
		return Done( "Not on DEFENDERS team." );

	m_path.SetMinLookAheadDistance( me->GetDesiredPathLookAheadRange() );
	m_repathTimer.Invalidate();
	m_lingerTimer.Invalidate();
	m_upgradeCheckTimer.Invalidate();
	m_readyTimer.Start( 30.0f );
	m_bHasGoal = false;

	return Continue();
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
ActionResult< CTFBot > CTFBotMVMDefender::Update( CTFBot *me, float interval )
{
	if ( !TFGameRules() || !TFGameRules()->IsMannVsMachineMode() )
		return Done( "Not in MVM." );

	if ( me->GetTeamNumber() != TF_TEAM_PVE_DEFENDERS )
		return Done( "Not on DEFENDERS team." );

	// No wave in progress, and we have enough currency to buy an upgrade, so go do that.
	if ( m_upgradeCheckTimer.IsElapsed() )
	{
		m_upgradeCheckTimer.Start( 1.0f );

		if ( CTFBotMVMBuyUpgrades::IsPossible( me ) )
			return ChangeTo( new CTFBotMVMBuyUpgrades(), "Between waves, buy upgrades" );
	}

	if ( m_readyTimer.IsElapsed() )
	{
		ReadyForWave( me );
	}

	// Scouts should go look for currency
	if ( TryCollectCurrency( me, m_path, m_repathTimer ) )
	{
		m_bHasGoal = false;
		return Continue();
	}

	// Bomb threat is active, switch to aggressive bomb defence
	if ( CTFBotMVMDefendBomb::IsPossible( me ) )
		return ChangeTo( new CTFBotMVMDefendBomb(), "Bomb threat active - defend the bomb!" );

	// Normal wander behaviour
	if ( !m_bHasGoal )
	{
		if ( !m_repathTimer.IsElapsed() )
			return Continue();

		m_repathTimer.Start( 1.0f );
		m_lingerTimer.Invalidate();

		if ( !SelectWanderGoal( me ) )
			return Continue();

		ComputePathToGoal( me );
	}

	const float flStandRange = 250.0f;
	if ( ( me->GetAbsOrigin() - m_goalPos ).AsVector2D().IsLengthLessThan( flStandRange ) )
	{
		// We're ready...
		ReadyForWave( me );

		if ( !m_lingerTimer.HasStarted() )
		{
			m_lingerTimer.Start( RandomFloat( 5.0f, 9.0f ) );
		}
		else if ( m_lingerTimer.IsElapsed() )
		{
			m_bHasGoal = false;
		}

		return Continue();
	}

	if ( m_repathTimer.IsElapsed() )
	{
		ComputePathToGoal( me );
		m_repathTimer.Start( RandomFloat( 2.0f, 3.0f ) );
	}

	if ( m_path.IsValid() )
	{
		m_path.Update( me );
	}
	else
	{
		m_bHasGoal = false;
	}

	return Continue();
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotMVMDefender::OnContact( CTFBot *me, CBaseEntity *other, CGameTrace *result )
{
	return TryContinue();
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotMVMDefender::OnStuck( CTFBot *me )
{
	m_bHasGoal = false;
	return TryContinue();
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotMVMDefender::OnMoveToSuccess( CTFBot *me, const Path *path )
{
	return TryContinue();
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotMVMDefender::OnMoveToFailure( CTFBot *me, const Path *path, MoveToFailureType reason )
{
	m_bHasGoal = false;
	return TryContinue();
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
CTFBotMVMDefendBomb::CTFBotMVMDefendBomb( void )
{
	m_bomb       = NULL;
	m_carrier    = NULL;
	m_bombPos    = vec3_origin;
	m_standPos   = vec3_origin;
	m_bHasTarget = false;
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
bool CTFBotMVMDefendBomb::IsPossible( CTFBot *me )
{
	if ( !TFGameRules() || !TFGameRules()->IsMannVsMachineMode() )
		return false;

	if ( me->GetTeamNumber() != TF_TEAM_PVE_DEFENDERS )
		return false;

	if ( GetTank() )
		return true;

	CBaseEntity *pEnt = NULL;
	while ( ( pEnt = gEntList.FindEntityByClassname( pEnt, "item_teamflag" ) ) != NULL )
	{
		CCaptureFlag *pFlag = dynamic_cast< CCaptureFlag * >( pEnt );
		if ( !pFlag )
			continue;

		Vector flagPos = pFlag->WorldSpaceCenter();

		// Case 1: bomb is being carried by a living player outside invader spawn
		if ( pFlag->IsStolen() )
		{
			CTFPlayer *pCarrier = ToTFPlayer( pFlag->GetOwnerEntity() );
			if ( !pCarrier || !pCarrier->IsAlive() )
				continue;

			if ( IsPointInsideInvaderSpawnRoom( pCarrier->WorldSpaceCenter() ) )
				continue;

			CNavArea *pArea = TheNavMesh->GetNearestNavArea( pCarrier->WorldSpaceCenter() );
			if ( IsNavAreaInsideInvaderSpawnRoom( pArea ) )
				continue;

			return true;
		}

		// Case 2: bomb is on the ground and outside invader spawn
		if ( !IsPointInsideInvaderSpawnRoom( flagPos ) )
		{
			CNavArea *pArea = TheNavMesh->GetNearestNavArea( flagPos );
			if ( !IsNavAreaInsideInvaderSpawnRoom( pArea ) )
				return true;
		}
	}

	return false;
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
void CTFBotMVMDefendBomb::UpdateBombTarget( CTFBot *me )
{
	m_bomb       = NULL;
	m_carrier    = NULL;
	m_bHasTarget = false;

	CBaseEntity *pEnt = NULL;
	while ( ( pEnt = gEntList.FindEntityByClassname( pEnt, "item_teamflag" ) ) != NULL )
	{
		CCaptureFlag *pFlag = dynamic_cast< CCaptureFlag * >( pEnt );
		if ( !pFlag )
			continue;

		m_bomb    = pFlag;
		m_bombPos = pFlag->WorldSpaceCenter();

		if ( pFlag->IsStolen() )
		{
			CTFPlayer *pCarrier = ToTFPlayer( pFlag->GetOwnerEntity() );
			if ( pCarrier && pCarrier->IsAlive() &&
				 !IsPointInsideInvaderSpawnRoom( pCarrier->WorldSpaceCenter() ) )
			{
				m_carrier    = pCarrier;
				m_bHasTarget = true;
				return;
			}
		}
		else
		{
			// Dropped bomb that is still outside spawn
			if ( !IsPointInsideInvaderSpawnRoom( m_bombPos ) )
			{
				m_bHasTarget = true;
				return;
			}
		}
	}
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
Vector CTFBotMVMDefendBomb::SelectStandPosAround( const Vector &center, float minRadius, float maxRadius ) const
{
	CNavArea *pSeed = TheNavMesh->GetNearestNavArea( center, false, 600.0f, false, true, TEAM_ANY );
	if ( !pSeed )
		return center;

	CUtlVector< CNavArea * > nearby;
	CollectSurroundingAreas( &nearby, pSeed, maxRadius,
		50.0f, 200.0f );

	CUtlVector< CNavArea * > valid;
	for ( int i = 0; i < nearby.Count(); ++i )
	{
		CNavArea *pArea = nearby[i];
		if ( !pArea || IsNavAreaInsideInvaderSpawnRoom( pArea ) )
			continue;

		float dist = ( pArea->GetCenter() - center ).AsVector2D().Length();
		if ( dist < minRadius || dist > maxRadius )
			continue;

		valid.AddToTail( pArea );
	}

	if ( valid.Count() == 0 )
		return center;

	return valid[ RandomInt( 0, valid.Count() - 1 ) ]->GetCenter();
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
ActionResult< CTFBot > CTFBotMVMDefendBomb::OnStart( CTFBot *me, Action< CTFBot > *priorAction )
{
	m_path.SetMinLookAheadDistance( me->GetDesiredPathLookAheadRange() );
	m_repathTimer.Invalidate();
	m_bomb       = NULL;
	m_carrier    = NULL;
	m_standPos   = vec3_origin;
	m_bHasTarget = false;

	return Continue();
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
// Doesn't seem to work all the time.
bool CTFBotMVMDefendBomb::ShouldFocusTank( CTFBot *me ) const
{
	// Check if our tank currently exists
	if ( !GetTank() )
		return false;

	if ( !m_bHasTarget )
		return true;

	// Pyros will ALWAYS focus the tank
	if ( me->GetPlayerClass()->GetClassIndex() == TF_CLASS_PYRO )
		return true;

	// Gather all active defender bots to make 50/50 split to fight the tank or defend/attack the bomb carrier.
	CUtlVector< CTFBot * > defenders;
	for ( int i = 1; i <= gpGlobals->maxClients; ++i )
	{
		CTFPlayer *pPlayer = ToTFPlayer( UTIL_PlayerByIndex( i ) );
		if ( !pPlayer || !pPlayer->IsBot() || pPlayer->GetTeamNumber() != TF_TEAM_PVE_DEFENDERS )
			continue;

		CTFBot *pBot = dynamic_cast< CTFBot * >( pPlayer );
		if ( pBot )
			defenders.AddToTail( pBot );
	}

	int totalDefenders = defenders.Count();
	if ( totalDefenders <= 0 )
		return false;

	// Count the non-Pyro defender bots
	CUtlVector< CTFBot * > Defenders;
	int Pyros = 0;
	for ( int i = 0; i < totalDefenders; ++i )
	{
		if ( defenders[i]->GetPlayerClass()->GetClassIndex() == TF_CLASS_PYRO )
			Pyros++;
		else
			Defenders.AddToTail( defenders[i] );
	}

	int targetTankGroupSize = totalDefenders / 2;
	int nonPyrosNeededForTank = clamp( targetTankGroupSize - Pyros, 0, Defenders.Count() );

	int meIndex = -1;
	for ( int i = 0; i < Defenders.Count(); ++i )
	{
		if ( Defenders[i] == me )
		{
			meIndex = i;
			break;
		}
	}

	if ( meIndex >= 0 && meIndex < nonPyrosNeededForTank )
		return true;

	return false;
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
ActionResult< CTFBot > CTFBotMVMDefendBomb::Update( CTFBot *me, float interval )
{
	if ( !TFGameRules() || !TFGameRules()->IsMannVsMachineMode() )
		return Done( "Not in MVM." );

	if ( me->GetTeamNumber() != TF_TEAM_PVE_DEFENDERS )
		return Done( "Not on DEFENDERS team." );

	// No wave in progress, and we have enough currency to buy an upgrade, so go do that.
    if ( CTFBotMVMBuyUpgrades::IsPossible( me ) )
    	return ChangeTo( new CTFBotMVMBuyUpgrades(), "Between waves, buy upgrades" );

	// Scouts should go look for currency
	if ( TryCollectCurrency( me, m_path, m_repathTimer ) )
		return Continue();

	UpdateBombTarget( me );

	// Threat gone, return to normal approach-zone defence
	if ( !CTFBotMVMDefendBomb::IsPossible( me ) || ( !m_bHasTarget && !GetTank() ) )
		return ChangeTo( new CTFBotMVMDefender(), "Bomb threat gone, resume normal defence" );

	Vector focusPos;
	bool bFocusingTank = ShouldFocusTank( me );

	if ( bFocusingTank )
	{
		focusPos = GetTank()->WorldSpaceCenter();
	}
	else
	{
		if ( m_carrier != NULL )
		{
			focusPos = m_carrier->WorldSpaceCenter();
		}
		else
		{
			focusPos = m_bombPos;
		}
	}

	const float flArrived = 140.0f;
	if ( m_repathTimer.IsElapsed() ||
		 ( me->GetAbsOrigin() - m_standPos ).AsVector2D().LengthSqr() < ( flArrived * flArrived ) )
	{
		if ( bFocusingTank )
		{
			// Wander around and flank the tank boss closely
			m_standPos = SelectStandPosAround( focusPos, 100.0f, 300.0f );
		}
		else if ( m_carrier )
		{
			m_standPos = SelectStandPosAround( focusPos, 180.0f, 780.0f );
		}
		else
		{
			m_standPos = SelectStandPosAround( focusPos, 100.0f, 950.0f );
		}

		CTFBotPathCost cost( me, FASTEST_ROUTE );
		m_path.Compute( me, m_standPos, cost, 0.0f, true );
		m_repathTimer.Start( bFocusingTank ? RandomFloat( 1.0f, 2.0f ) : ( m_carrier ? RandomFloat( 1.2f, 2.2f ) : RandomFloat( 2.0f, 3.5f ) ) );
	}

	if ( m_path.IsValid() )
		m_path.Update( me );
	else if ( m_repathTimer.GetRemainingTime() > 0.5f )
		m_repathTimer.Start( 0.5f );

	return Continue();
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotMVMDefendBomb::OnStuck( CTFBot *me )
{
	m_repathTimer.Invalidate();
	return TryContinue();
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotMVMDefendBomb::OnMoveToSuccess( CTFBot *me, const Path *path )
{
	return TryContinue();
}

EventDesiredResult< CTFBot > CTFBotMVMDefendBomb::OnMoveToFailure( CTFBot *me, const Path *path, MoveToFailureType reason )
{
	m_repathTimer.Invalidate();
	return TryContinue();
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
QueryResultType CTFBotMVMDefendBomb::ShouldAttack( const INextBot *me, const CKnownEntity *them ) const
{
	return ANSWER_YES;
}

//---------------------------------------------------------------------------------------------
// CTFBotMVMBuyUpgrades
//---------------------------------------------------------------------------------------------
CTFBotMVMBuyUpgrades::CTFBotMVMBuyUpgrades( void )
{
	m_nFailedPurchases = 0;
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
bool CTFBotMVMBuyUpgrades::IsPossible( CTFBot *me )
{
	if ( !CTFBotMVMDefender::IsPossible( me ) || !TFObjectiveResource() )
		return false;

	// Only between waves
	if ( !TFObjectiveResource()->GetMannVsMachineIsBetweenWaves() )
		return false;

	if ( IsReadyForWave( me ) )
		return false;

	// Must have at least one upgrade station on the map
	if ( gEntList.FindEntityByClassname( NULL, "func_upgradestation" ) == NULL )
		return false;

	CUtlVector< AffordableUpgrade_t > upgrades;
	CollectAffordableUpgrades( me, &upgrades );
	return upgrades.Count() > 0;
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
ActionResult< CTFBot > CTFBotMVMBuyUpgrades::OnStart( CTFBot *me, Action< CTFBot > *priorAction )
{
	m_path.SetMinLookAheadDistance( me->GetDesiredPathLookAheadRange() );
	m_repathTimer.Invalidate();
	m_giveUpTimer.Start( 60.0f );
	m_nFailedPurchases = 0;
	return Continue();
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
ActionResult< CTFBot > CTFBotMVMBuyUpgrades::Update( CTFBot *me, float interval )
{
	if ( !TFGameRules() || !TFGameRules()->IsMannVsMachineMode() )
		return Done( "Not in MVM." );

	if ( me->GetTeamNumber() != TF_TEAM_PVE_DEFENDERS )
		return Done( "Not on DEFENDERS team." );

	const int nMaxFailedPurchases = 10;
	if ( m_giveUpTimer.IsElapsed() || m_nFailedPurchases >= nMaxFailedPurchases )
	{
		ReadyForWave( me );
	}

	if ( !IsPossible( me ) )
		return Finish( me, "Finished upgrading, wave started" );

	// Find nearest upgrade station
	CBaseEntity *pClosestStation = NULL;
	float flMinDistSqr = FLT_MAX;
	Vector myPos = me->GetAbsOrigin();

	CBaseEntity *pEntity = NULL;
	while ( ( pEntity = gEntList.FindEntityByClassname( pEntity, "func_upgradestation" ) ) != NULL )
	{
		float flDistSqr = ( pEntity->WorldSpaceCenter() - myPos ).LengthSqr();
		if ( flDistSqr < flMinDistSqr )
		{
			flMinDistSqr = flDistSqr;
			pClosestStation = pEntity;
		}
	}

	if ( !pClosestStation )
		return Finish( me, "No upgrade station found" );

	// Already inside the station volume?
	bool bIsInsideStation = IsPointInsideEntityBounds( myPos, pClosestStation )
						 || me->m_Shared.IsInUpgradeZone();

	if ( !bIsInsideStation )
	{
		// Path to a walkable point inside the brush
		if ( m_repathTimer.IsElapsed() || !m_path.IsValid() )
		{
			Vector goal;
			if ( !SelectUpgradeStationGoal( pClosestStation, goal ) )
				return Finish( me, "Could not find goal to upgrade station" );

			CTFBotPathCost cost( me, FASTEST_ROUTE );
			m_path.Compute( me, goal, cost, 0.0f, true );
			m_repathTimer.Start( 1.0f );
		}

		if ( m_path.IsValid() )
		{
			m_path.Update( me );
			return Continue();
		}

		return Continue();
	}

	// We are inside the upgrade station, so we can start buying upgrades.
	CUtlVector< AffordableUpgrade_t > upgrades;
	CollectAffordableUpgrades( me, &upgrades );
	if ( upgrades.Count() == 0 )
		return Continue();

	const AffordableUpgrade_t &choice = upgrades[ RandomInt( 0, upgrades.Count() - 1 ) ];

	me->BeginPurchasableUpgrades();
	if ( !g_hUpgradeEntity->PlayerPurchasingUpgrade( me, choice.m_iSlot, choice.m_iUpgrade, false, false, false ) )
	{
		++m_nFailedPurchases;
	}
	me->EndPurchasableUpgrades();

	return Continue();
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
ActionResult< CTFBot > CTFBotMVMBuyUpgrades::Finish( CTFBot *me, const char *reason )
{
	if ( me->IsPlayerClass( TF_CLASS_MEDIC ) || me->IsPlayerClass( TF_CLASS_ENGINEER ) )
		return Done( reason );

	if ( CTFBotMVMDefendBomb::IsPossible( me ) )
		return ChangeTo( new CTFBotMVMDefendBomb(), reason );

	return ChangeTo( new CTFBotMVMDefender(), reason );
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotMVMBuyUpgrades::OnStuck( CTFBot *me )
{
	m_repathTimer.Invalidate();
	return TryContinue();
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotMVMBuyUpgrades::OnMoveToSuccess( CTFBot *me, const Path *path )
{
	return TryContinue();
}

//---------------------------------------------------------------------------------------------
// Purpose:
//---------------------------------------------------------------------------------------------
EventDesiredResult< CTFBot > CTFBotMVMBuyUpgrades::OnMoveToFailure( CTFBot *me, const Path *path, MoveToFailureType reason )
{
	m_repathTimer.Invalidate();
	return TryContinue();
}