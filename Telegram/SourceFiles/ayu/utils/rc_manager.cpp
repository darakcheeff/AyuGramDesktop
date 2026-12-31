#include "ayu/utils/rc_manager.h"

std::unordered_set<ID> default_developers = {};
std::unordered_set<ID> default_channels = {};

void RCManager::start() {
}

void RCManager::makeRequest() {
}

void RCManager::sendRequest() {
}

bool RCManager::tryRetryWithExteraFallback() {
	return false;
}

void RCManager::gotResponse() {
}

void RCManager::gotFailure(QNetworkReply::NetworkError) {
}

void RCManager::clearSentRequest() {
}

bool RCManager::parseResponse(const QByteArray &) {
	return false;
}

RCManager::~RCManager() = default;
