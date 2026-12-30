#ifndef TF_BOT_ENGINEER_RELOCATE_H
#define TF_BOT_ENGINEER_RELOCATE_H

#include "Path/NextBotPathFollow.h"

class CBaseObject;
class CTFBotHintSentrygun;


// has the objective moved away from this nest?
bool IsEngineerNestOutOfPosition( CTFBot *me, const Vector &nest );

// is our Teleporter Entrance too far from where we spawn now, and is there a better place for it?
bool FindBetterTeleportEntranceSpot( CTFBot *me, Vector *spotOut );

bool ShouldCarryTeleportEntrance( CTFBot *me, Vector *spotOut );


//---------------------------------------------------------------------------------------------
// Pick up one building and put it down where it belongs in a nest. An Entrance goes right on the given spot.
class CTFBotEngineerMoveBuilding : public Action< CTFBot >
{
public:
	CTFBotEngineerMoveBuilding( CBaseObject *building, const Vector &nest, float nestYaw );

	virtual ActionResult< CTFBot >	OnStart( CTFBot *me, Action< CTFBot > *priorAction );
	virtual ActionResult< CTFBot >	Update( CTFBot *me, float interval );
	virtual void					OnEnd( CTFBot *me, Action< CTFBot > *nextAction );
	virtual ActionResult< CTFBot >	OnResume( CTFBot *me, Action< CTFBot > *interruptingAction );

	virtual EventDesiredResult< CTFBot > OnStuck( CTFBot *me );

	virtual QueryResultType			ShouldHurry( const INextBot *me ) const;

	virtual const char *GetName( void ) const	{ return "EngineerMoveBuilding"; };

private:
	CHandle< CBaseObject > m_building;
	Vector m_nest;
	float m_nestYaw;

	bool m_isCarrying;
	bool m_hasSpot;
	Vector m_spot;
	float m_spotYaw;
	int m_spotTries;

	PathFollower m_path;
	CountdownTimer m_repathTimer;
	CountdownTimer m_giveUpTimer;
	CountdownTimer m_pickUpTimer;
	CountdownTimer m_searchTimer;
	CountdownTimer m_placeTimer;
	CountdownTimer m_rotateTimer;

	void PickUp( CTFBot *me );
	void Place( CTFBot *me );
	bool SelectSpot( CTFBot *me );
	void MoveTo( CTFBot *me, const Vector &goal, RouteType routeType );
};


//---------------------------------------------------------------------------------------------
// The objective moved. Take whatever we have to a new nest: Dispenser, Sentry, Teleporter Exit.
class CTFBotEngineerRelocate : public Action< CTFBot >
{
public:
	CTFBotEngineerRelocate( const Vector &nest, CTFBotHintSentrygun *sentryBuildHint );

	virtual ActionResult< CTFBot >	OnStart( CTFBot *me, Action< CTFBot > *priorAction );
	virtual ActionResult< CTFBot >	Update( CTFBot *me, float interval );

	virtual const char *GetName( void ) const	{ return "EngineerRelocate"; };

private:
	Vector m_nest;
	float m_nestYaw;
	CHandle< CTFBotHintSentrygun > m_sentryBuildHint;

	CountdownTimer m_objectiveTimer;
	int m_sentryTriesLeft;

	CHandle< CBaseObject > m_lastMoved;
	int m_moveTriesLeft;

	bool IsMisplaced( CBaseObject *building, float maxRange ) const;
};


#endif // TF_BOT_ENGINEER_RELOCATE_H
