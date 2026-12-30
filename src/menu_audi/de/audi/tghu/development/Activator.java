/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 * mib1-carplay - ocupa el sitio del Activator de desarrollo del menu de Audi (va antes en el classpath; el original no se
 * toca). Arranca lo mismo que el original, para que el menu verde siga igual, y ademas nuestro Enganche.
 * El menu de Audi lo carga al final, cuando ya funciona, y si falla sigue sin el (BundleInfo.start atrapa cualquier error). */
package de.audi.tghu.development;

import es.mib1.Enganche;
import org.osgi.framework.BundleActivator;
import org.osgi.framework.BundleContext;

public class Activator implements BundleActivator {
    private final BundleActivator app = new de.audi.tghu.development.app.AppActivator();
    private final BundleActivator sm = new de.audi.tghu.development.sm.SMActivator();
    private final BundleActivator hmi = new de.audi.tghu.development.hmi.HMIActivator();
    private Enganche nuestro;

    public void start(BundleContext c) throws Exception {
        app.start(c);
        sm.start(c);
        hmi.start(c);
        try { nuestro = new Enganche(); nuestro.start(c); } catch (Throwable t) { nuestro = null; }
    }
    public void stop(BundleContext c) throws Exception {
        try { if (nuestro != null) nuestro.stop(c); } catch (Throwable t) { }
        app.stop(c);
        sm.stop(c);
        hmi.stop(c);
    }
}
