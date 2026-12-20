#pragma once

#include "data/data_peer_id.h"

#include <QString>
#include <memory>

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class Show;
} // namespace Ui

namespace Ayu::PendingFolders {

void TrackSession(not_null<Main::Session*> session);

void PromptOnJoinRequest(
	not_null<Main::Session*> session,
	std::shared_ptr<Ui::Show> show,
	PeerId peerId,
	const QString &inviteHash,
	const QString &title,
	bool isGroup);

} // namespace Ayu::PendingFolders
