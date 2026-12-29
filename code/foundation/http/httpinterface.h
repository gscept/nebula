#pragma once
#ifndef HTTP_HTTPINTERFACE_H
#define HTTP_HTTPINTERFACE_H
//------------------------------------------------------------------------------
/**
    @class Http::HttpInterface
    
    The HttpInterface launches the HttpServer thread and is the communication
    interface with the HttpServer thread.
    
    @copyright
    (C) 2008 Radon Labs GmbH
    (C) 2013-2020 Individual contributors, see AUTHORS file
*/
#include "core/types.h"
#include "interface/interfacebase.h"
#include "core/refcounted.h"
#include "core/singleton.h"

//------------------------------------------------------------------------------
namespace Http
{
class HttpInterface : public Interface::InterfaceBase
{
    __DeclareClass(HttpInterface);
    __DeclareInterfaceSingleton(HttpInterface);
public:
    /// constructor
    HttpInterface();
    /// destructor
    virtual ~HttpInterface();
    /// open the interface object
    virtual void Open();
    /// set the tcp port for the http handler
    void SetTcpPort(ushort port);
    /// set the address to listen on, "any" for all network interfaces, default is this machine only
    void SetHostName(const Util::String& n);
protected:
    ushort tcpPort;
    Util::String hostName;
};

//------------------------------------------------------------------------------
/**
*/
inline void
HttpInterface::SetTcpPort(ushort port)
{
    this->tcpPort = port;
}

//------------------------------------------------------------------------------
/**
*/
inline void
HttpInterface::SetHostName(const Util::String& n)
{
    this->hostName = n;
}
        
} // namespace HttpInterface
//------------------------------------------------------------------------------
#endif
    
    