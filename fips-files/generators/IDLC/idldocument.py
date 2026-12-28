default_namespace = "Game"
import os
#------------------------------------------------------------------------------
##
#
def GetNamespace(document):
    if "namespace" in document:
        return document["namespace"]
    return default_namespace

#------------------------------------------------------------------------------
## Write header for csharp file
#
def WriteCSHeader(f, source):
    f.WriteLine("//------------------------------------------------------------------------------")
    f.WriteLine("/**")
    f.IncreaseIndent()
    f.WriteLine("This file was generated with Nebula's IDL compiler tool.")
    f.WriteLine('Source: {}'.format(source));
    f.WriteLine("DO NOT EDIT")
    f.DecreaseIndent()
    f.WriteLine("*/")
    f.WriteLine("using Nebula;")

#------------------------------------------------------------------------------
## Write header for include file
#
def WriteIncludeHeader(f, source):
    f.WriteLine("#pragma once")
    f.WriteLine("//------------------------------------------------------------------------------")
    f.WriteLine("/**")
    f.IncreaseIndent()
    f.WriteLine("This file was generated with Nebula's IDL compiler tool.")
    f.WriteLine('Source: {}'.format(source));
    f.WriteLine("DO NOT EDIT")
    f.DecreaseIndent()
    f.WriteLine("*/")

#------------------------------------------------------------------------------
## parse and write include statements to file
#
def WriteIncludes(f, document):
    if isinstance(document, dict):
        if "includes" in document:
            for include in document["includes"]:
                f.Write("#include \"")
                f.Write(include)
                f.Write("\"\n")
    elif isinstance(document, list):
        for include in document:
            f.Write("#include \"")
            f.Write(include)
            f.Write("\"\n")

#------------------------------------------------------------------------------
## Write source file header
#
def WriteSourceHeader(f, filename):
    f.WriteLine("//------------------------------------------------------------------------------")
    f.WriteLine('//  {}'.format(filename.lower()))
    f.WriteLine("//  (C) Individual contributors, see AUTHORS file")
    f.WriteLine("//")
    f.WriteLine("//  MACHINE GENERATED, DON'T EDIT!")
    f.WriteLine("//------------------------------------------------------------------------------")
    

#------------------------------------------------------------------------------
##
#
def AddInclude(f, relativePath):
    f.WriteLine('#include "{}"'.format(relativePath))

#------------------------------------------------------------------------------
##
#
def BeginNamespace(f, document):
    f.WriteLine("//------------------------------------------------------------------------------")
    f.Write("namespace ")
    if "namespace" in document:
        f.Write(document["namespace"])
    else:
        f.Write(default_namespace)
    f.WriteLine("")
    f.WriteLine("{")
    f.WriteLine("")

#------------------------------------------------------------------------------
##
#
def EndNamespace(f, document):
    f.Write("} // namespace ")
    if "namespace" in document:
        f.Write(document["namespace"])
    else:
        f.Write(default_namespace)
    f.Write("\n")

#------------------------------------------------------------------------------
##
#
def BeginNamespaceOverride(f, document, namespace):
    f.WriteLine("//------------------------------------------------------------------------------")
    f.Write("namespace ")
    f.Write(namespace)
    f.WriteLine("")
    f.WriteLine("{")
    f.IncreaseIndent()

#------------------------------------------------------------------------------
##
#
def EndNamespaceOverride(f, document, namespace):
    f.DecreaseIndent()
    f.Write("} // namespace ")
    f.WriteLine(namespace)
