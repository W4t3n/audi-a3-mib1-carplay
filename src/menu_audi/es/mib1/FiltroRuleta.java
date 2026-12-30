/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 * mib1-carplay - FiltroRuleta: corre DENTRO del menu de Audi y se queda la ruleta y BACK mientras se ve CarPlay.
 * EXPERIMENTO: comparado con el menu real (lsd.jxe), probado en el PC y en el coche (29-12-2026).
 *
 * Regla de seguridad: ante cualquier duda, la tecla llega a Audi. CarPlay tiene que ir tocando un fichero (senal);
 * si deja de hacerlo (se cierra, se cuelga), a los 3 s Audi recupera la ruleta. */
package es.mib1;

import de.audi.atip.hmi.event.KeyEvent;
import de.esolutions.fw.util.commons.job.BaseJobFilter;
import java.io.File;

public final class FiltroRuleta extends BaseJobFilter implements Runnable {
    /* numeros de KeyEvent.getID() (xEventRecorder) */
    static final int PULSAR = 10401, SOLTAR = 10402, GIRAR = 10403, MOVER = 10404;
    /* KeyEvent.KEY_BACK e INC_MENU_ENTER (pulsar y girar la ruleta), leidos en el menu real; el volumen es el 16 */
    static final int T_BACK = 15, T_RULETA = 17;
    static final int VUELTA_MS = 200, CADUCA = 15;   /* 15 vueltas = 3 s */

    private final File senal;
    private volatile boolean activo, fin;
    private long antes, largo;                       /* ultima fecha y tamano vistos; no se comparan con la hora, que cambia con el GPS */
    private int quieta = CADUCA;
    private boolean debeBack, debeRuleta;            /* pulsacion que se quedo el filtro: su soltar tampoco va a Audi */

    public FiltroRuleta(String fichero) { senal = new File(fichero); antes = senal.lastModified(); largo = senal.length(); }

    public void enqueue(Object o, int prioridad) {
        boolean mia = false;
        try { mia = esMia(o); } catch (Throwable t) { mia = false; }
        if (!mia) super.enqueue(o, prioridad);
    }

    private synchronized boolean esMia(Object o) {
        if (!(o instanceof KeyEvent)) return false;
        KeyEvent e = (KeyEvent) o;
        int id = e.getID(), t = e.getKeyCode();
        if (t != T_BACK && t != T_RULETA) return false;
        if (id == SOLTAR) {
            boolean d = t == T_BACK ? debeBack : debeRuleta;
            if (t == T_BACK) debeBack = false; else debeRuleta = false;
            return d;
        }
        if (id == PULSAR) {
            if (t == T_BACK) debeBack = activo; else debeRuleta = activo;
            return activo;
        }
        return activo && (id == GIRAR || id == MOVER);
    }

    /** una vuelta de vigilancia */
    void mira() {
        boolean hay = senal.exists();
        long f = hay ? senal.lastModified() : 0, n = hay ? senal.length() : 0;
        if (!hay) quieta = CADUCA;
        else if (f != antes || n != largo) quieta = 0;
        else if (quieta < CADUCA) quieta++;
        antes = f; largo = n;
        activo = quieta < CADUCA;
    }
    boolean activo() { return activo; }
    public void para() { fin = true; activo = false; }

    public void run() {
        while (!fin) {
            try { mira(); Thread.sleep(VUELTA_MS); } catch (Throwable t) { activo = false; }
        }
        activo = false;
    }
}
