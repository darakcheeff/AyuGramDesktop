#include "apiwrap.h"
// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ayu/data/entities.h"

namespace AyuMessages {

void addEditedMessage(not_null<HistoryItem*> item);
[[nodiscard]] std::vector<AyuMessageBase> getEditedMessages(
	not_null<HistoryItem*> item,
	ID minId,
	ID maxId,
	int totalLimit);
[[nodiscard]] bool hasRevisions(not_null<HistoryItem*> item);
void removeEditedMessage(ID fakeId);

void addDeletedMessage(not_null<HistoryItem*> item);
[[nodiscard]] std::vector<AyuMessageBase> getDeletedMessages(
	not_null<PeerData*> peer,
	ID topicId,
	ID minId,
	ID maxId,
	int totalLimit,
	const QString &searchQuery = QString());
[[nodiscard]] bool hasDeletedMessages(not_null<PeerData*> peer, ID topicId);
void removeDeletedMessage(not_null<HistoryItem*> item);
void removeDeletedMessage(not_null<PeerData*> peer, ID messageId);
void clearDeletedMessages(not_null<PeerData*> peer, ID topicId);

void addLocalMessage(not_null<HistoryItem *> item);
std::vector<AyuMessageBase> getLocalMessages(not_null<PeerData*> peer, ID topicId, ID minId, ID maxId, int totalLimit);
std::vector<AyuMessageBase> searchLocalMessages(not_null<Main::Session*> session, const QString &query, PeerData *peer = nullptr, PeerData *fromPeer = nullptr, int totalLimit = 50);
void clearLocalMessages(int olderThanSecs = 0);
MTPmessages_Messages getLocalMTPMessages(not_null<PeerData*> peer, ID topicId, ID minId, ID maxId, int totalLimit);
void saveCachedDialogs(ID userId, int folderId, const std::vector<char> &serialized);
std::vector<char> getCachedDialogs(ID userId, int folderId);
bool isOffline(not_null<Main::Session*> session);
void restoreDeletedInSlice(not_null<History*> history, const QVector<MTPMessage> &slice);

} // namespace AyuMessages
