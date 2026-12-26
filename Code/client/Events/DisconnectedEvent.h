#pragma once

/**
 * @brief Dispatched when the client disconnects from the server.
 */
struct DisconnectedEvent
{
    DisconnectedEvent(bool aLost = false)
        : Lost(aLost)
    {
    }

    bool Lost; // the connection went away by itself: a timeout, or the server closed it
};
