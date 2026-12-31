//========= Copyright Valve Corporation, All rights reserved. ============//
// tf_bot_engineer_move_to_build.h
// Engineer moving into position to build
// Michael Booth, February 2009

#ifndef TF_BOT_ENGINEER_MOVE_TO_BUILD_H
#define TF_BOT_ENGINEER_MOVE_TO_BUILD_H

#include "Path/NextBotPathFollow.h"

class CTFBotHintSentrygun;


// returns false if there's no bomb outside of the robots' spawn
bool FindActiveBomb( CTFBot *me, Vector *bombPos, bool *isCarried );


class CTFBotEngineerMoveToBuild : public Action< CTFBot >
{
public:
	CTFBotEngineerMoveToBuild( bool isRelocating = false )	{ m_isRelocating = isRelocating; }

	virtual ActionResult< CTFBot >	OnStart( CTFBot *me, Action< CTFBot > *priorAction );
	virtual ActionResult< CTFBot >	Update( CTFBot *me, float interval );

	virtual EventDesiredResult< CTFBot > OnStuck( CTFBot *me );
	virtual EventDesiredResult< CTFBot > OnMoveToSuccess( CTFBot *me, const Path *path );
	virtual EventDesiredResult< CTFBot > OnMoveToFailure( CTFBot *me, const Path *path, MoveToFailureType reason );

	virtual EventDesiredResult< CTFBot > OnTerritoryLost( CTFBot *me, int territoryID );
	virtual EventDesiredResult< CTFBot > OnTerritoryCaptured( CTFBot *me, int territoryID );

	virtual const char *GetName( void ) const	{ return "EngineerMoveToBuild"; };

private:
	CHandle< CTFBotHintSentrygun > m_sentryBuildHint;
	Vector m_sentryBuildLocation;

	bool m_hasBuildSpot;
	bool m_isRelocating;				// taking the buildings we have with us
	CountdownTimer m_entranceTimer;

	PathFollower m_path;
	CountdownTimer m_repathTimer;

	CUtlVector< CTFBotArea > m_sentryAreaVector;
	float m_totalSurfaceArea;
	void CollectBuildAreas( CTFBot *me );

	void SelectBuildLocation( CTFBot *me );
	Vector SelectMvMDefenderBuildLocation( CTFBot *me ) const;
	CountdownTimer m_fallBackTimer;
};

#endif // TF_BOT_ENGINEER_MOVE_TO_BUILD_H
