import 'dart:js_interop';
import 'dart:js_interop_unsafe';

@JS('window')
external JSObject get _window;

({String? code, String? error}) readWebOAuthParams() {
  final params = Uri.base.queryParameters;
  final code = params['oauth_code']?.trim();
  final error = params['oauth_error']?.trim();
  return (
    code: (code != null && code.isNotEmpty) ? code : null,
    error: (error != null && error.isNotEmpty) ? error : null,
  );
}

void clearWebOAuthParams() {
  try {
    final uri = Uri.base;
    if (!uri.queryParameters.containsKey('oauth_code') &&
        !uri.queryParameters.containsKey('oauth_error')) {
      return;
    }
    final filtered = Map<String, String>.from(uri.queryParameters)
      ..remove('oauth_code')
      ..remove('oauth_error');
    final nextUri = uri.replace(
      queryParameters: filtered.isEmpty ? null : filtered,
    );
    final history = _window.getProperty<JSObject>('history'.toJS);
    history.callMethod<JSAny?>(
      'replaceState'.toJS,
      null,
      ''.toJS,
      nextUri.toString().toJS,
    );
  } catch (_) {}
}

bool redirectWebToUrl(String url) {
  try {
    final location = _window.getProperty<JSObject>('location'.toJS);
    location.callMethod<JSAny?>('assign'.toJS, url.toJS);
    return true;
  } catch (_) {
    return false;
  }
}
