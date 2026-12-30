//========= Copyright Valve Corporation, All rights reserved. ============//
// tf_bot_engineer_building.h
// At building location, constructing buildings
// Michael Booth, May 2010

#ifndef TF_BOT_ENGINEER_BUILDING_H
#define TF_BOT_ENGINEER_BUILDING_H

class CBaseObject;
class CObjectSentrygun;
class CTFBotHintSentrygun;
class CTFWeaponBuilder;


//---------------------------------------------------------------------------------------------

const float EngineerBlueprintRange = 75.0f;

bool IsEngineerInDanger( CTFBot *me );
bool IsSentryInTrouble( CObjectSentrygun *sentry );
bool IsBuildingDamaged( CBaseObject *building );

bool DropToGround( Vector *pos );
float ComputeSentryYaw( CTFBot *me, const Vector &spot );
bool IsBuildingSpaceClear( CTFBot *me, int objectType, const Vector &ground );

bool IsInBlueprintRange( CTFBot *me, const Vector &spot );

CTFWeaponBuilder *HoldBlueprintOver( CTFBot *me, int objectType, int objectMode, const Vector &spot );


//---------------------------------------------------------------------------------------------
class CTFBotEngineerBuilding : public Action< CTFBot >
{
public:
	CTFBotEngineerBuilding( void );
	CTFBotEngineerBuilding( CTFBotHintSentrygun *sentryBuildHint );
	CTFBotEngineerBuilding( const Vector &sentryBuildSpot );

	virtual ActionResult< CTFBot >	OnStart( CTFBot *me, Action< CTFBot > *priorAction );
	virtual ActionResult< CTFBot >	Update( CTFBot *me, float interval );
	virtual void					OnEnd( CTFBot *me, Action< CTFBot > *nextAction );

	virtual ActionResult< CTFBot >	OnResume( CTFBot *me, Action< CTFBot > *interruptingAction );

	virtual EventDesiredResult< CTFBot > OnTerritoryLost( CTFBot *me, int territoryID );
	virtual EventDesiredResult< CTFBot > OnTerritoryCaptured( CTFBot *me, int territoryID );

	virtual const char *GetName( void ) const	{ return "EngineerBuilding"; };

private:
	CountdownTimer m_getAmmoTimer;
	CountdownTimer m_repathTimer;
	CountdownTimer m_walkBehindTimer;

	CountdownTimer m_dispenserRetryTimer;
	CountdownTimer m_teleportExitRetryTimer;

	PathFollower m_path;

	CHandle< CTFBotHintSentrygun > m_sentryBuildHint;

	bool m_hasPreciseSentrySpot;
	Vector m_sentrySpot;
	float m_sentryYaw;
	int m_sentryTriesLeft;

	CountdownTimer m_territoryRangeTimer;
	CountdownTimer m_relocateTimer;
	CountdownTimer m_strayTimer;
	CountdownTimer m_entranceTimer;
	bool m_isSentryOutOfPosition;
	bool CheckIfSentryIsOutOfPosition( CTFBot *me ) const;

	CHandle< CBaseObject > m_workTarget;
	bool m_wasInCombat;

	void UpgradeAndMaintainBuildings( CTFBot *me );
	CBaseObject *SelectWorkTarget( CTFBot *me ) const;
	void WorkOnBuilding( CTFBot *me, CObjectSentrygun *mySentry, CBaseObject *target );
	void GuardNest( CTFBot *me, CObjectSentrygun *mySentry );
};


#endif // TF_BOT_ENGINEER_BUILDING_H
