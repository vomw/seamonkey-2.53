/* -*- Mode: C++; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* vim: set ts=8 sts=2 et sw=2 tw=80: */
/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

/* diagnostic reporting for CSS style sheet parser */

#ifndef mozilla_css_ErrorReporter_h_
#define mozilla_css_ErrorReporter_h_

#include "nsStringFwd.h"

struct nsCSSToken;
class nsCSSScanner;
class nsIDocument;
class nsIURI;

namespace mozilla {
class ServoStyleSheet;
class StyleSheet;

namespace css {

class Loader;

// FIXME(emilio): Probably better to call this ErrorBuilder or something?
class MOZ_STACK_CLASS ErrorReporter final
{
public:
  ErrorReporter(const nsCSSScanner &aScanner,
                const StyleSheet *aSheet,
                const Loader *aLoader,
                nsIURI *aURI);
  ErrorReporter(const ServoStyleSheet *aSheet,
                const Loader *aLoader,
                nsIURI *aURI);

  ~ErrorReporter();

  static void ReleaseGlobals();
  static void EnsureGlobalsInitialized()
  {
    if (MOZ_UNLIKELY(!sInitialized)) {
      InitGlobals();
    }
  }

  static bool ShouldReportErrors(const nsIDocument&);
  static bool ShouldReportErrors(const StyleSheet* aSheet,
                                 const Loader* aLoader);

  void OutputError();
  void OutputError(uint32_t aLineNumber, uint32_t aLineOffset);
  void OutputError(uint32_t aLineNumber,
                   uint32_t aLineOffset,
                   const nsACString& aSource);
  void ClearError();

  // In all overloads of ReportUnexpected, aMessage is a stringbundle
  // name, which will be processed as a format string with the
  // indicated number of parameters.

  // no parameters
  void ReportUnexpected(const char *aMessage);
  // one parameter, a string
  void ReportUnexpected(const char *aMessage, const nsString& aParam);
  // one parameter, a token
  void ReportUnexpected(const char *aMessage, const nsCSSToken& aToken);
  // one parameter which has already been escaped appropriately
  void ReportUnexpectedUnescaped(const char* aMessage,
                                 const nsAutoString& aParam);
  // two parameters, a token and a character, in that order
  void ReportUnexpected(const char *aMessage, const nsCSSToken& aToken,
                        char16_t aChar);
  // two parameters, a param and a value
  void ReportUnexpected(const char *aMessage, const nsString& aParam,
                        const nsString& aValue);

  // for ReportUnexpectedEOF, aExpected can be either a stringbundle
  // name or a single character.  In the former case there may not be
  // any format parameters.
  void ReportUnexpectedEOF(const char *aExpected);
  void ReportUnexpectedEOF(char16_t aExpected);

private:
  void AddToError(const nsString &aErrorText);
  static void InitGlobals();

  static bool sInitialized;
  static bool sReportErrors;

  bool IsServo() const;

  nsString mError;
  nsString mErrorLine;
  nsString mFileName;
  const nsCSSScanner *mScanner;
  const StyleSheet* mSheet;
  const Loader* mLoader;
  nsIURI* mURI;
  uint32_t mErrorLineNumber;
  uint32_t mPrevErrorLineNumber;
  uint32_t mErrorColNumber;
};

} // namespace css
} // namespace mozilla

#endif // mozilla_css_ErrorReporter_h_
