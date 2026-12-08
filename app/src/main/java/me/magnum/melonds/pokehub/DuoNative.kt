package me.magnum.melonds.pokehub

/**
 * PokéHub Emu, Duo (Phase 7c): Zugang zum Duo-Client im Kern (core/duo_client, cpp/pokehub/PokeHubJNI.cpp).
 * Der Client ist ein Zustandsautomat ohne Netz – das Netz macht [DuoTransport]. Eingaben (tick, httpDone, ws…,
 * create/join/leave) bitte nur über [DuoTransport] (ein Thread, Reihenfolge der WebSocket-Nachrichten); [revision]
 * und [pageJson] dürfen aus jedem Thread kommen.
 */
object DuoNative {
    external fun tick(nowMs: Long)

    /** Was das Netz tun soll: JSON-Liste mit { k: http | wsOpen | wsSend | wsClose, … } (PokeHubAndroid.h) */
    fun takeRequests(): String = String(takeRequestsBytes(), Charsets.UTF_8)

    /** Antwort auf eine HTTP-Anfrage; [status] 0 = keine Antwort (Netz weg, Zeitüberschreitung) */
    fun httpDone(id: Int, status: Int, body: String) = httpDoneBytes(id, status, body.toByteArray(Charsets.UTF_8))

    external fun wsOpened(conn: Int)
    fun wsMessage(conn: Int, text: String) = wsMessageBytes(conn, text.toByteArray(Charsets.UTF_8))
    external fun wsClosed(conn: Int)

    fun create() = createNative()
    fun join(code: String) = joinBytes(code.toByteArray(Charsets.UTF_8))
    fun leave() = leaveNative()
    fun clearError() = clearErrorNative()

    /** Steigt bei jeder sichtbaren Änderung (Status, Seiten, Partner-KP) – billig, zum Pollen */
    external fun revision(): Long

    /** Duo-Seite (core/hub_views views::duoPage): { status, mySlot, me, partner } */
    fun pageJson(): String = String(pageJsonBytes(), Charsets.UTF_8)

    /** Steigt nur, wenn sich die Soul-Link-Paare ändern (nicht bei KP-Änderungen) – zum Pollen nach [revision] */
    external fun linksRevision(): Long

    /** Soul-Link-Paare (core/hub_views views::duoLinks): { todo, pairs, rows, byKey, partners, marks, open, check, box, graves, … } oder „null“ */
    fun linksJson(): String = String(linksJsonBytes(), Charsets.UTF_8)

    /** Paar ändern (core/duo_state duo::linkAction): confirm|link|unlink|none|ignore|restore; false = nicht erlaubt.
     *  Nur über [DuoTransport.linkAction] (Duo-Thread). */
    fun linkAction(act: String, a: String, b: String): Boolean =
        linkActionBytes(act.toByteArray(Charsets.UTF_8), a.toByteArray(Charsets.UTF_8), b.toByteArray(Charsets.UTF_8))

    /** Tod im Duo (core/duo_state duo::fateAction): kill | revive; false = nichts zu tun. Nur über
     *  [DuoTransport.fateAction] (Duo-Thread). */
    fun fateAction(act: String, a: String, b: String): Boolean =
        fateActionBytes(act.toByteArray(Charsets.UTF_8), a.toByteArray(Charsets.UTF_8), b.toByteArray(Charsets.UTF_8))

    /** „Partner wählen“ für [key] (views::duoPick): { self, loc, current, groups } oder {} – beliebiger Thread */
    fun pickJson(key: String): String = String(pickJsonBytes(key.toByteArray(Charsets.UTF_8)), Charsets.UTF_8)

    private external fun takeRequestsBytes(): ByteArray
    private external fun httpDoneBytes(id: Int, status: Int, body: ByteArray)
    private external fun wsMessageBytes(conn: Int, text: ByteArray)
    private external fun createNative()
    private external fun joinBytes(code: ByteArray)
    private external fun leaveNative()
    private external fun clearErrorNative()
    private external fun pageJsonBytes(): ByteArray
    private external fun linksJsonBytes(): ByteArray
    private external fun linkActionBytes(act: ByteArray, a: ByteArray, b: ByteArray): Boolean
    private external fun pickJsonBytes(key: ByteArray): ByteArray
    private external fun fateActionBytes(act: ByteArray, a: ByteArray, b: ByteArray): Boolean
}
