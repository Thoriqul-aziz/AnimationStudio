# AI integration (design only, Phase 4)
One interface per capability (image, edit, text, speech, music, effects, recognition, lip-sync). Adapters implement only what they support. Requests are asynchronous, cancellable, with timeouts over HTTPS. Failures keep prompt and references for retry or provider switch. Voice cloning requires recorded consent.
