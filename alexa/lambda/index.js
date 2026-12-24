const Alexa = require('ask-sdk-core');
const mqtt = require('mqtt');

const BROKER = { host: 'broker.emqx.io', port: 1883 };
const TOPIC_CALL = 'your_prefix/call';

function publishCall(name) {
    return new Promise((resolve, reject) => {
        const client = mqtt.connect(BROKER);
        const timer = setTimeout(() => {
            client.end(true);
            reject(new Error('mqtt timeout'));
        }, 5000);
        client.on('connect', () => {
            client.publish(TOPIC_CALL, name, { qos: 1 }, (err) => {
                clearTimeout(timer);
                client.end();
                if (err) {
                    reject(err);
                } else {
                    resolve();
                }
            });
        });
        client.on('error', (err) => {
            clearTimeout(timer);
            client.end(true);
            reject(err);
        });
    });
}

const LaunchRequestHandler = {
    canHandle(handlerInput) {
        return Alexa.getRequestType(handlerInput.requestEnvelope) === 'LaunchRequest';
    },
    handle(handlerInput) {
        const speakOutput = 'Silent Bell is ready. Who should I call?';
        return handlerInput.responseBuilder.speak(speakOutput).reprompt(speakOutput).getResponse();
    }
};

const CallIntentHandler = {
    canHandle(handlerInput) {
        return Alexa.getRequestType(handlerInput.requestEnvelope) === 'IntentRequest'
            && Alexa.getIntentName(handlerInput.requestEnvelope) === 'CallIntent';
    },
    async handle(handlerInput) {
        const slot = Alexa.getSlotValue(handlerInput.requestEnvelope, 'name');
        const name = (slot || 'family').toString().slice(0, 24);
        let speakOutput;
        try {
            await publishCall(name);
            speakOutput = 'Calling ' + name + '. The lamp is blinking blue.';
        } catch (err) {
            console.log('publish failed', err);
            speakOutput = 'Sorry, I could not reach Silent Bell.';
        }
        return handlerInput.responseBuilder.speak(speakOutput).getResponse();
    }
};

const HelpIntentHandler = {
    canHandle(handlerInput) {
        return Alexa.getRequestType(handlerInput.requestEnvelope) === 'IntentRequest'
            && Alexa.getIntentName(handlerInput.requestEnvelope) === 'AMAZON.HelpIntent';
    },
    handle(handlerInput) {
        const speakOutput = 'Say: call Sami. The lamp will blink blue so Sami sees it.';
        return handlerInput.responseBuilder.speak(speakOutput).reprompt(speakOutput).getResponse();
    }
};

const CancelAndStopIntentHandler = {
    canHandle(handlerInput) {
        return Alexa.getRequestType(handlerInput.requestEnvelope) === 'IntentRequest'
            && ['AMAZON.CancelIntent', 'AMAZON.StopIntent'].includes(Alexa.getIntentName(handlerInput.requestEnvelope));
    },
    handle(handlerInput) {
        return handlerInput.responseBuilder.speak('Goodbye!').getResponse();
    }
};

const FallbackIntentHandler = {
    canHandle(handlerInput) {
        return Alexa.getRequestType(handlerInput.requestEnvelope) === 'IntentRequest'
            && Alexa.getIntentName(handlerInput.requestEnvelope) === 'AMAZON.FallbackIntent';
    },
    handle(handlerInput) {
        const speakOutput = 'Sorry, I did not get that. Say: call Sami.';
        return handlerInput.responseBuilder.speak(speakOutput).reprompt(speakOutput).getResponse();
    }
};

const SessionEndedRequestHandler = {
    canHandle(handlerInput) {
        return Alexa.getRequestType(handlerInput.requestEnvelope) === 'SessionEndedRequest';
    },
    handle(handlerInput) {
        return handlerInput.responseBuilder.getResponse();
    }
};

const ErrorHandler = {
    canHandle() {
        return true;
    },
    handle(handlerInput, error) {
        console.log('error', error);
        const speakOutput = 'Sorry, something went wrong. Please try again.';
        return handlerInput.responseBuilder.speak(speakOutput).reprompt(speakOutput).getResponse();
    }
};

exports.handler = Alexa.SkillBuilders.custom()
    .addRequestHandlers(
        LaunchRequestHandler,
        CallIntentHandler,
        HelpIntentHandler,
        CancelAndStopIntentHandler,
        FallbackIntentHandler,
        SessionEndedRequestHandler)
    .addErrorHandlers(ErrorHandler)
    .lambda();
